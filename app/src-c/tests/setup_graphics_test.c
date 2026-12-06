/* Graphics bundle staging into the runtime, on a fake home. */
#include "../runtime/setup.c"
#include <assert.h>
#include <limits.h>
#include <string.h>
#include <unistd.h>

static void fixture(const char* home, const char* relative, const char* bytes) {
    char* path = join_path(home, relative);
    char* parent = strdup(path);
    *strrchr(parent, '/') = '\0';
    assert(mkdir_p(parent));
    FILE* f = fopen(path, "wb");
    assert(f);
    assert(fputs(bytes, f) >= 0);
    assert(fclose(f) == 0);
    free(parent);
    free(path);
}

int main(int argc, char** argv) {
    const char* home = argc > 1 ? argv[1] : "/tmp/ms-setup-graphics-test-home";
    char cleanup[512];
    /* Idempotent re-runs: bare runs reuse the default home (CI passes a fresh one). */
    snprintf(cleanup, sizeof(cleanup), "rm -rf \"%s\"", home);
    (void)system(cleanup);

    {
        /* Graphics bundle staging: the WFDXCompat launcher companion lands in
         * runtime/wfdxcompat, and a bundle without that lane still stages. */
        char* root = join_path(home, "graphics-root");
        char* winemetal = join_path(root, "Graphics/dll/dxmt/x86_64-unix/winemetal.so");
        char* companion = join_path(home, "runtime/wfdxcompat/x86_64-windows/wfdx-launchers-v1.dll");
        char* wfdx_lane = join_path(root, "Graphics/dll/wfdxcompat");
        char* wfdx_home = join_path(home, "runtime/wfdxcompat");
        char copy_macho[PATH_MAX * 2];
        fixture(home, "graphics-root/Graphics/dll/dxmt/x86_64-windows/d3d11.dll", "dxmt d3d11");
        fixture(home, "graphics-root/Graphics/dll/wfdxcompat/x86_64-windows/wfdx-launchers-v1.dll", "companion");
        fixture(home, "graphics-root/Graphics/dll/wfdxcompat-agility/x86_64-windows/d3d12.dll", "agility frontend");
        /* DXMT staging ad-hoc signs winemetal.so, so it must be a real Mach-O. */
        snprintf(copy_macho, sizeof(copy_macho), "cp /bin/echo \"%s\"", winemetal);
        fixture(home, "graphics-root/Graphics/dll/dxmt/x86_64-unix/winemetal.so", "");
        assert(system(copy_macho) == 0);
        assert(stage_graphics_lanes(home, root));
        assert(access(companion, R_OK) == 0);
        {
            char* agility = join_path(home, "runtime/wfdxcompat-agility/x86_64-windows/d3d12.dll");
            assert(access(agility, R_OK) == 0);
            free(agility);
        }
        remove_path_tree(wfdx_lane);
        remove_path_tree(wfdx_home);
        assert(stage_graphics_lanes(home, root));
        assert(access(wfdx_home, F_OK) != 0);
        free(root);
        free(winemetal);
        free(companion);
        free(wfdx_lane);
        free(wfdx_home);
    }

    printf("graphics staging tests passed\n");
    return 0;
}
