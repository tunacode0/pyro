/* Compiled for wasm32 by validate.py: field offsets the STATE watch specs assume. */
#include <stddef.h>
#include "doomdef.h"
#include "d_player.h"
#include "p_mobj.h"
int off_mo = offsetof(player_t, mo);
int off_health = offsetof(player_t, health);
int off_kills = offsetof(player_t, killcount);
int off_x = offsetof(mobj_t, x);
int off_y = offsetof(mobj_t, y);
int off_angle = offsetof(mobj_t, angle);
