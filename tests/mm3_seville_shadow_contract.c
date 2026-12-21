/* Exercise production startup with an isolated cache and local stock models. */
#include "../src/mm3_seville_shadow.c"
#include <assert.h>
#include "../src/string_ci.c"

const char *(*g_xbox_path_rewrite)(const char *path);

BOOL xbox_translate_path(const char *path, xbox_host_char *host, DWORD size)
{
    const char *name;
    if (strcmp(path, taxi_path) == 0) name = "taxi.cmp";
    else if (strcmp(path, flame_path) == 0) name = "flame.cmp";
    else if (strcmp(path, cache_taxi_path) == 0) name = "cached_taxi.cmp";
    else if (strcmp(path, retail_cache) == 0) name = "retail.cmp";
    else if (strcmp(path, normalized_cache) == 0) name = "normalized.cmp";
    else return FALSE;
#ifdef _WIN32
    return MultiByteToWideChar(CP_UTF8, 0, name, -1, host, (int)size) > 0;
#else
    return snprintf(host, size, "%s", name) < (int)size;
#endif
}

int main(int argc, char **argv)
{
    assert(argc == 3);
    mm3_seville_shadow_init();
    if (!strcmp(argv[1], "skip")) {
        assert(g_xbox_path_rewrite == NULL);
    } else {
        const char *expected = !strcmp(argv[1], "retail") ? retail_cache : normalized_cache;
        assert(g_xbox_path_rewrite);
        assert(g_xbox_path_rewrite(taxi_path) == expected);
        assert(g_xbox_path_rewrite("\\??\\d:\\data\\shared\\cars\\seville.2\\body.cmp") == expected);
        assert(g_xbox_path_rewrite("\\Device\\CdRom0\\Data\\Shared\\Cars\\Seville.2\\body.cmp") == expected);
        assert(g_xbox_path_rewrite("d:/data/shared/cars/Seville.2/body.cmp") == expected);
        assert(g_xbox_path_rewrite(flame_path) == NULL);
        assert(g_xbox_path_rewrite("D:\\Data\\Shared\\Cars\\Seville_lod1.2\\body.cmp") == NULL);
        assert(g_xbox_path_rewrite("D:\\Data\\Shared\\Cars\\Seville.2\\bg.cdds") == NULL);
        if (!strcmp(argv[2], "stock-cache")) {
            assert(cached_taxi_is_original());
            assert(g_xbox_path_rewrite(cache_taxi_path) == expected);
            assert(g_xbox_path_rewrite("\\??\\Z:\\Data\\Shared\\Cars\\Seville.2\\body.cmp") == expected);
            assert(g_xbox_path_rewrite("\\Device\\Harddisk0\\Partition5\\Data\\Shared\\Cars\\Seville.2\\body.cmp") == expected);
        } else {
            assert(!cached_taxi_is_original());
            assert(g_xbox_path_rewrite(cache_taxi_path) == NULL);
        }
    }
    return 0;
}
