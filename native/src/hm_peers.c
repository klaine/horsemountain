#include "hm_peers.h"

#ifdef _WIN32
/* Winsock stands in for BSD sockets on Windows: the same calls, once it is started, with its own close and its
 * own switch to non-blocking. A socket is a kernel handle, whose low 32 bits are all that count, so it fits
 * the `int` the header keeps. */
#include <winsock2.h>
#include <ws2tcpip.h>
#include <process.h>
#include <sys/types.h>
typedef int hm_socklen;
#define hm_close_socket(fd) closesocket((SOCKET)(fd))
#define getpid _getpid
#else
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
typedef socklen_t hm_socklen;
#define hm_close_socket(fd) close(fd)
#endif
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HM_PEER_MAGIC 0x484D5031u /* "HMP1" */

typedef struct {
    uint32_t magic;
    uint32_t id;
    float    x, y, z;
    float    heading;
    float    speed;
    int32_t  run_idx;
    int32_t  mode;
    char     name[24];
} hm_peer_pkt;

static const float PEER_COLORS[HM_MAX_PEERS][3] = {
    { 0.96f, 0.42f, 0.24f }, /* Alpine Vermilion */
    { 0.26f, 0.88f, 0.62f }, /* Glacier Mint */
    { 0.96f, 0.78f, 0.22f }  /* Summit Gold */
};

void hm_peers_init(hm_peers *p) {
    memset(p, 0, sizeof(*p));
    p->sock_fd = -1;
    p->local_id = 0x52494445u ^ (uint32_t)getpid();
    snprintf(p->local_name, sizeof(p->local_name), "Rider-%u", (unsigned)(p->local_id & 0xFFu));
    snprintf(p->status, sizeof(p->status), "Solo (Offline)");
}

void hm_peers_stop(hm_peers *p) {
    if (p->sock_fd >= 0) {
        hm_close_socket(p->sock_fd);
        p->sock_fd = -1;
    }
    p->role = HM_PEER_OFF;
    memset(p->peers, 0, sizeof(p->peers));
    p->active_count = 0;
    p->gpu_peer_count = 0;
    snprintf(p->status, sizeof(p->status), "Solo (Offline)");
}

static int open_udp_socket(uint16_t bind_port) {
#ifdef _WIN32
    static bool wsa_started = false;
    if (!wsa_started) {
        WSADATA wsa;
        if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return -1;
        wsa_started = true;
    }
#endif
    int fd = (int)socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return -1;
    int yes = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, (const char *)&yes, sizeof(yes));
#ifdef _WIN32
    u_long nonblocking = 1;
    ioctlsocket((SOCKET)fd, FIONBIO, &nonblocking);
#else
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0) fcntl(fd, F_SETFL, flags | O_NONBLOCK);
#endif
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl(INADDR_ANY);
    sa.sin_port = htons(bind_port);
    if (bind(fd, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
        hm_close_socket(fd);
        return -1;
    }
    return fd;
}

bool hm_peers_host(hm_peers *p, uint16_t port, const char *name) {
    hm_peers_stop(p);
    if (port == 0) port = HM_PEER_PORT;
    if (name && name[0]) snprintf(p->local_name, sizeof(p->local_name), "%s", name);
    int fd = open_udp_socket(port);
    if (fd < 0) {
        snprintf(p->status, sizeof(p->status), "Host failed (UDP %u busy)", (unsigned)port);
        return false;
    }
    p->sock_fd = fd;
    p->role = HM_PEER_HOST;
    p->host_port = port;
    snprintf(p->status, sizeof(p->status), "Hosting UDP :%u (0/%d riders)", (unsigned)port, HM_MAX_PEERS);
    return true;
}

bool hm_peers_join(hm_peers *p, const char *host_ip, uint16_t port, const char *name) {
    hm_peers_stop(p);
    if (port == 0) port = HM_PEER_PORT;
    if (!host_ip || !host_ip[0]) host_ip = "127.0.0.1";
    if (name && name[0]) snprintf(p->local_name, sizeof(p->local_name), "%s", name);
    struct in_addr addr;
    if (inet_pton(AF_INET, host_ip, &addr) != 1) {
        snprintf(p->status, sizeof(p->status), "Invalid IP: %s", host_ip);
        return false;
    }
    int fd = open_udp_socket(0);
    if (fd < 0) {
        snprintf(p->status, sizeof(p->status), "Socket error joining %s", host_ip);
        return false;
    }
    p->sock_fd = fd;
    p->role = HM_PEER_GUEST;
    p->host_ipv4 = addr.s_addr;
    p->host_port = port;
    snprintf(p->status, sizeof(p->status), "Joined %s:%u", host_ip, (unsigned)port);
    return true;
}

static void upsert_peer(hm_peers *p, const hm_peer_pkt *pkt, uint32_t src_ip, uint16_t src_port) {
    if (pkt->id == p->local_id) return;
    int slot = -1;
    for (int i = 0; i < HM_MAX_PEERS; i++) {
        if (p->peers[i].active && p->peers[i].id == pkt->id) { slot = i; break; }
        if (!p->peers[i].active && slot < 0) slot = i;
    }
    if (slot < 0) return;
    hm_peer_rider *r = &p->peers[slot];
    if (!r->active) {
        memset(r, 0, sizeof(*r));
        r->active = true;
        r->id = pkt->id;
        r->r = PEER_COLORS[slot][0];
        r->g = PEER_COLORS[slot][1];
        r->b = PEER_COLORS[slot][2];
        r->prev_x = pkt->x; r->prev_y = pkt->y; r->prev_z = pkt->z; r->prev_heading = pkt->heading;
    } else {
        r->prev_x = r->x; r->prev_y = r->y; r->prev_z = r->z; r->prev_heading = r->heading;
    }
    r->x = pkt->x; r->y = pkt->y; r->z = pkt->z;
    r->heading = pkt->heading;
    r->speed = pkt->speed;
    r->run_idx = pkt->run_idx;
    r->mode = pkt->mode;
    r->interp_t = 0.0f;
    r->age_since_rx = 0.0f;
    r->addr_ipv4 = src_ip;
    r->addr_port = src_port;
    memcpy(r->name, pkt->name, sizeof(r->name) - 1);
    r->name[sizeof(r->name) - 1] = '\0';
}

void hm_peers_inject_test(hm_peers *p, hm_vec3 pos, float heading, int run_idx, const char *name) {
    hm_peer_pkt pkt;
    memset(&pkt, 0, sizeof(pkt));
    pkt.magic = HM_PEER_MAGIC;
    pkt.id = 0xCAFE0001u;
    pkt.x = pos.x; pkt.y = pos.y; pkt.z = pos.z;
    pkt.heading = heading;
    pkt.speed = 16.0f;
    pkt.run_idx = run_idx;
    pkt.mode = 0;
    snprintf(pkt.name, sizeof(pkt.name), "%s", name ? name : "AlpinePeer");
    upsert_peer(p, &pkt, 0, 0);
}

void hm_peers_step(hm_peers *p, hm_vec3 local_pos, float local_heading, float local_speed,
                   int run_idx, int mode, float dt, float time_sec) {
    p->gpu_peer_count = 0;

    /* 1. Drain incoming UDP packets if connected */
    if (p->sock_fd >= 0 && p->role != HM_PEER_OFF) {
        hm_peer_pkt pkt;
        struct sockaddr_in from;
        hm_socklen from_len = sizeof(from);
        for (int tries = 0; tries < 24; tries++) {
            ssize_t n = recvfrom(p->sock_fd, (char *)&pkt, sizeof(pkt), 0, (struct sockaddr *)&from, &from_len);
            if (n != (ssize_t)sizeof(pkt)) break;
            if (pkt.magic != HM_PEER_MAGIC) continue;
            upsert_peer(p, &pkt, from.sin_addr.s_addr, ntohs(from.sin_port));

            /* Star relay: host forwards incoming guest updates to other connected guests */
            if (p->role == HM_PEER_HOST) {
                for (int i = 0; i < HM_MAX_PEERS; i++) {
                    const hm_peer_rider *dst = &p->peers[i];
                    if (!dst->active || dst->id == pkt.id || dst->addr_port == 0) continue;
                    struct sockaddr_in to;
                    memset(&to, 0, sizeof(to));
                    to.sin_family = AF_INET;
                    to.sin_addr.s_addr = dst->addr_ipv4;
                    to.sin_port = htons(dst->addr_port);
                    (void)sendto(p->sock_fd, (const char *)&pkt, sizeof(pkt), 0, (struct sockaddr *)&to, sizeof(to));
                }
            }
        }

        /* 2. Broadcast local rider state at 10 Hz (`PEERS.every = 0.1s`) */
        p->send_accum += dt;
        if (p->send_accum >= 0.10f) {
            p->send_accum = 0.0f;
            hm_peer_pkt out;
            memset(&out, 0, sizeof(out));
            out.magic = HM_PEER_MAGIC;
            out.id = p->local_id;
            out.x = local_pos.x; out.y = local_pos.y; out.z = local_pos.z;
            out.heading = local_heading;
            out.speed = local_speed;
            out.run_idx = run_idx;
            out.mode = mode;
            snprintf(out.name, sizeof(out.name), "%s", p->local_name);

            if (p->role == HM_PEER_GUEST) {
                struct sockaddr_in to;
                memset(&to, 0, sizeof(to));
                to.sin_family = AF_INET;
                to.sin_addr.s_addr = p->host_ipv4;
                to.sin_port = htons(p->host_port);
                (void)sendto(p->sock_fd, (const char *)&out, sizeof(out), 0, (struct sockaddr *)&to, sizeof(to));
            } else if (p->role == HM_PEER_HOST) {
                for (int i = 0; i < HM_MAX_PEERS; i++) {
                    const hm_peer_rider *dst = &p->peers[i];
                    if (!dst->active || dst->addr_port == 0) continue;
                    struct sockaddr_in to;
                    memset(&to, 0, sizeof(to));
                    to.sin_family = AF_INET;
                    to.sin_addr.s_addr = dst->addr_ipv4;
                    to.sin_port = htons(dst->addr_port);
                    (void)sendto(p->sock_fd, (const char *)&out, sizeof(out), 0, (struct sockaddr *)&to, sizeof(to));
                }
            }
        }
    }

    /* 3. Interpolate active peers (`PEERS.late = 0.15s`), expire silent peers (`gone = 6.0s`), emit GPU instances */
    int cnt = 0;
    for (int i = 0; i < HM_MAX_PEERS; i++) {
        hm_peer_rider *r = &p->peers[i];
        if (!r->active) continue;
        r->age_since_rx += dt;
        if (r->age_since_rx > 6.0f && p->role != HM_PEER_OFF) {
            r->active = false;
            continue;
        }
        cnt++;
        r->interp_t = fminf(1.0f, r->interp_t + dt / 0.15f);
        float rx = r->prev_x + (r->x - r->prev_x) * r->interp_t;
        float ry = r->prev_y + (r->y - r->prev_y) * r->interp_t;
        float rz = r->prev_z + (r->z - r->prev_z) * r->interp_t;
        float dh = r->heading - r->prev_heading;
        while (dh >  3.14159265f) dh -= 6.2831853f;
        while (dh < -3.14159265f) dh += 6.2831853f;
        float rh = r->prev_heading + dh * r->interp_t;

        if (r->run_idx == run_idx && p->gpu_peer_count < HM_MAX_PEERS) {
            p->gpu_peers[p->gpu_peer_count++] = (hm_gpu_foe){
                rx, ry, rz, 1.04f, rh,
                r->r, r->g, r->b, 1.0f, 0.0f, 0.35f, 6.0f,
                r->speed > 1.0f ? (time_sec * 5.2f + (float)i) : 0.0f, 0.0f, 0.0f, 0.0f
            };
        }
    }
    p->active_count = cnt;
    if (p->role == HM_PEER_HOST) {
        snprintf(p->status, sizeof(p->status), "Host :%u (%d/%d riders)", (unsigned)p->host_port, cnt, HM_MAX_PEERS);
    }
}
