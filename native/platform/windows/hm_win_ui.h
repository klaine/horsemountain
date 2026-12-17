#ifndef HM_WIN_UI_H
#define HM_WIN_UI_H

/*
 * The Windows host's overlay: what the macOS host builds from AppKit views (`platform/macos/hm_macos.m`) — the
 * two-line HUD and its Menu/Pack/Map pills, the event banner and context prompt, the floating damage callouts,
 * HP bar, peer tags, bounty and trail signs, the kill-ladder bar, the corner minimap, the ink resort map, the
 * resort menu with its graphics tab, the pack, and the run's finish sheet. Laid out in AppKit's points (origin
 * at the bottom left) as there, and drawn in Direct3D over the finished frame.
 */

#ifndef COBJMACROS
#define COBJMACROS
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <d3d11.h>

#include "hm_game.h"

typedef struct hm_ui hm_ui;

hm_ui *hm_ui_create(ID3D11Device *dev, ID3D11DeviceContext *ctx, const char *hlsl_dir, const char *cache_dir,
                    hm_game *game, char *err, int err_cap);
void hm_ui_destroy(hm_ui *ui);

/* Draws the overlay over `rtv` (`w` by `h` pixels; `scale` pixels to a point). */
void hm_ui_draw(hm_ui *ui, ID3D11RenderTargetView *rtv, float w, float h, float scale);

/* Pointer events in window pixels (origin top left). A press the overlay takes is not the game's. */
bool hm_ui_mouse_down(hm_ui *ui, float x, float y);
void hm_ui_mouse_up(hm_ui *ui, float x, float y);
void hm_ui_mouse_move(hm_ui *ui, float x, float y);
bool hm_ui_mouse_wheel(hm_ui *ui, float delta_y);

void hm_ui_toggle_menu(hm_ui *ui);
void hm_ui_toggle_pack(hm_ui *ui);
void hm_ui_toggle_map(hm_ui *ui);
void hm_ui_open_menu_tab(hm_ui *ui, int tab);
bool hm_ui_quit_requested(const hm_ui *ui);

#endif /* HM_WIN_UI_H */
