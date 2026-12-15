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

    {
        /* The wrapper's Vulkan driver is MetalVulkan's MoltenVK in the runtime, never Homebrew's: in the bundles
         * release's wrapper, and in one routed before that still names Homebrew's. */
        static const char* const wrappers[] = {
            "#!/bin/bash\n"
            "export WINEDLLPATH=\"$MS_LIB/wine/x86_64-windows:$MS_LIB/wine/i386-windows\"\n"
            "export DYLD_FALLBACK_LIBRARY_PATH=\"$MS_LIB:$MS_LIB/wine/x86_64-unix:${DYLD_FALLBACK_LIBRARY_PATH}\"\n"
            "export VK_ICD_FILENAMES=\"/opt/homebrew/etc/vulkan/icd.d/MoltenVK_icd.json\"\n",
            "#!/bin/bash\n"
            "# METALSHARP_DYLD_PASSTHROUGH_V1\n"
            "# METALSHARP_ROUTE_ENV_V1\n"
            "if [ -z \"${METALSHARP_PIPELINE:-}\" ]; then\n"
            "  export VK_ICD_FILENAMES=\"/opt/homebrew/etc/vulkan/icd.d/MoltenVK_icd.json\"\n"
            "elif [ \"$METALSHARP_PIPELINE\" != \"vkd3d\" ]; then\n"
            "  unset VK_ICD_FILENAMES\n"
            "fi\n"};
        char* wrapper = join_path(home, "runtime/wine/bin/metalsharp-wine");
        for (size_t i = 0; i < sizeof(wrappers) / sizeof(wrappers[0]); i++) {
            char* text;
            fixture(home, "runtime/wine/bin/metalsharp-wine", wrappers[i]);
            assert(ms_setup_wine_wrapper_ensure(home));
            text = read_file(wrapper, NULL);
            assert(text && !strstr(text, "/opt/homebrew"));
            assert(strstr(text, "  export VK_ICD_FILENAMES=\"$MS_LIB/moltenvk-vkmt/MoltenVK_icd.json\"\n"));
            assert(strstr(text, "# METALSHARP_ROUTE_ENV_V1") && strstr(text, "# METALSHARP_DYLD_PASSTHROUGH_V1"));
            free(text);
        }
        free(wrapper);
    }

    printf("graphics staging tests passed\n");
    return 0;
}
