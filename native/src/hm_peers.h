#ifndef HM_PEERS_H
#define HM_PEERS_H

#include <stdbool.h>
#include <stdint.h>
#include "hm_combat.h"
#include "hm_math.h"

/*
 * Native Peer-to-Peer Riding Together (`game/slopePeers.ts` parity):
 *   - Up to 3 remote riders in a star topology (Host relays on UDP 47747; Guests join host IP:port).
 *   - Sends rider position, heading, speed, piste index, mode, and name at 10 Hz (`every = 0.1s`).
 *   - Interpolates remote figures smoothly and expires silent peers after `6.0s` (`gone = 6`).
 *   - Zero sockets opened until explicitly Hosting or Joining.
 */

#define HM_MAX_PEERS     3
#define HM_PEER_PORT 47747

typedef enum {
    HM_PEER_OFF   = 0,
    HM_PEER_HOST  = 1,
    HM_PEER_GUEST = 2
} hm_peer_role;

typedef struct {
    bool     active;
    uint32_t id;
    char     name[24];
    float    r, g, b;
    float    x, y, z, heading, speed;
    float    prev_x, prev_y, prev_z, prev_heading;
    float    interp_t;
    int      run_idx;
    int      mode;      /* 0=skiing, 1=on_foot, 2=finished */
    float    age_since_rx;
    uint32_t addr_ipv4;
    uint16_t addr_port;
} hm_peer_rider;

typedef struct {
    hm_peer_role  role;
    int           sock_fd;
    uint32_t      local_id;
    char          local_name[24];
    uint32_t      host_ipv4;
    uint16_t      host_port;
    float         send_accum;
    hm_peer_rider peers[HM_MAX_PEERS];
    int           active_count;
    char          status[96];

    /* Ready-to-draw GPU skier instances for visible peers on the same piste */
    hm_gpu_foe    gpu_peers[HM_MAX_PEERS];
    int           gpu_peer_count;
} hm_peers;

void hm_peers_init(hm_peers *p);
void hm_peers_stop(hm_peers *p);
bool hm_peers_host(hm_peers *p, uint16_t port, const char *name);
bool hm_peers_join(hm_peers *p, const char *host_ip, uint16_t port, const char *name);

/* Step network I/O at 10 Hz, interpolate peer riders, and emit GPU instances. */
void hm_peers_step(hm_peers *p, hm_vec3 local_pos, float local_heading, float local_speed,
                   int run_idx, int mode, float dt, float time_sec);

/* Self-test helper: inject a synthetic peer packet to verify interpolation & GPU emission offline. */
void hm_peers_inject_test(hm_peers *p, hm_vec3 pos, float heading, int run_idx, const char *name);

#endif /* HM_PEERS_H */
