// UNITE: inert stand-ins for the TotK-only hooks that shared engine files still name.
#include "../rt.h"
#include <cstdio>
#include <cstdlib>
extern "C" {
bool totk_map_mouse_add(double, double) { return false; }
void totk_map_mouse_speed_set(const char*) {}
void totk_temp_unit_set(unsigned) {}
void totk_window_shape_hint(uint64_t) {}
volatile int g_cutscene_16x9 = 0;
}
void f_7a83e4_orig(Ctx* __restrict) { fprintf(stderr, "[unite] TotK hook reached\n"); abort(); }
