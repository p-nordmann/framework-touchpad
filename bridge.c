
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <libinput.h>
#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <link.h>
static int in_shell;
static char vertical_path[PATH_MAX];
static int external_scroll;
static double vertical = 1.0;

static int find_wsf(struct dl_phdr_info *info, size_t size, void *data) {
    (void)size; (void)data;
    return info->dlpi_name && strstr(info->dlpi_name, "libwsf_preload.so") != NULL;
}

static char curve_path[PATH_MAX], report_path[PATH_MAX];
static _Thread_local int applying;

/* Remove only our own entry before Shell can spawn children. */
__attribute__((constructor)) static void init_curve(void) {
    const char *env = getenv("LD_PRELOAD");
    Dl_info info;
    if (env && dladdr((void *)init_curve, &info) && info.dli_fname) {
        char *copy = strdup(env);
        if (copy) {
            char *rest = copy, *token, *write_pos = copy;
            while ((token = strsep(&rest, ": \t"))) {
                if (!*token || !strcmp(token, info.dli_fname)) continue;
                if (write_pos != copy) *write_pos++ = ':';
                size_t len = strlen(token);
                memmove(write_pos, token, len);
                write_pos += len;
            }
            *write_pos = 0;
            if (*copy) setenv("LD_PRELOAD", copy, 1);
            else unsetenv("LD_PRELOAD");
            free(copy);
        }
    }
    const char *dir = getenv("XDG_RUNTIME_DIR");
    if (!dir || strcmp(program_invocation_short_name, "gnome-shell")) return;
    if (strlen(dir) > PATH_MAX - 40) return;
    snprintf(curve_path, PATH_MAX, "%s/fwcurve/motion.bin", dir);
    snprintf(report_path, PATH_MAX, "%s/fwcurve/applied", dir);
    external_scroll = dl_iterate_phdr(find_wsf, NULL);
    snprintf(vertical_path, PATH_MAX, "%s/fwcurve/vertical", dir);
    in_shell = 1;
}

/* Called only on settings changes and device setup. Scroll scaling is separate below. */
static void set_motion(struct libinput_device *dev) {
    if (!in_shell || applying ||
        libinput_device_get_id_vendor(dev) != 0x093a ||
        libinput_device_get_id_product(dev) != 0x1343 ||
        libinput_device_config_tap_get_finger_count(dev) < 1)
        return;

    if (!external_scroll) {
        FILE *scroll = fopen(vertical_path,"rbe");
        double k;
        vertical = 1.0;
        if (scroll) {
            if (fread(&k,sizeof k,1,scroll)==1 && k>=0.1 && k<=2.0) vertical=k;
            fclose(scroll);
        }
    }
    FILE *f = fopen(curve_path, "rbe");
    if (!f) return;
    char tag[17] = {0};
    double values[66];  /* step, up to 64 points, overflow sentinel */
    size_t header = fread(tag, 1, 16, f);
    size_t n = fread(values, sizeof(double), 66, f);
    int valid = header == 16 && !ferror(f) && n >= 3 && n <= 65;
    fclose(f);
    if (!valid || values[0] <= 0 || values[1] != 0) return;
    for (size_t i = 0; i < n; ++i)
        if (!isfinite(values[i]) || values[i] < 0 || values[i] > 1000) return;

    applying = 1;
    struct libinput_config_accel *cfg =
        libinput_config_accel_create(LIBINPUT_CONFIG_ACCEL_PROFILE_CUSTOM);
    int ok = cfg &&
        libinput_config_accel_set_points(cfg, LIBINPUT_ACCEL_TYPE_MOTION,
                                          values[0], n - 1, values + 1)
            == LIBINPUT_CONFIG_STATUS_SUCCESS &&
        libinput_device_config_accel_apply(dev, cfg) == LIBINPUT_CONFIG_STATUS_SUCCESS &&
        libinput_device_config_accel_get_profile(dev) == LIBINPUT_CONFIG_ACCEL_PROFILE_CUSTOM;
    if (cfg) libinput_config_accel_destroy(cfg);
    applying = 0;
    FILE *report = fopen(report_path, "we");
    if (report) {
        fprintf(report, "%ld %s %s\n", (long)getpid(), tag, ok ? "accepted" : "rejected");
        fclose(report);
    }
}

enum libinput_config_status
libinput_device_config_accel_set_profile(struct libinput_device *dev,
                                         enum libinput_config_accel_profile profile) {
    __typeof__(&libinput_device_config_accel_set_profile) original =
        dlsym(RTLD_NEXT, "libinput_device_config_accel_set_profile");
    if (!original) return LIBINPUT_CONFIG_STATUS_UNSUPPORTED;
    enum libinput_config_status status = original(dev, profile);
    if (status == LIBINPUT_CONFIG_STATUS_SUCCESS) set_motion(dev);
    return status;
}

enum libinput_config_status
libinput_device_config_accel_set_speed(struct libinput_device *dev, double speed) {
    __typeof__(&libinput_device_config_accel_set_speed) original =
        dlsym(RTLD_NEXT, "libinput_device_config_accel_set_speed");
    if (!original) return LIBINPUT_CONFIG_STATUS_UNSUPPORTED;
    enum libinput_config_status status = original(dev, speed);
    if (status == LIBINPUT_CONFIG_STATUS_SUCCESS) set_motion(dev);
    return status;
}

/* Apply only to the built-in pad. Never scale twice if WSF is mapped.
 * Preserve zeros, timing, other axes and clients' end-of-scroll handling. */
static _Thread_local int reading;
#define WRAP_SCROLL(fn) \
double fn(struct libinput_event_pointer *ev, enum libinput_pointer_axis axis) { \
    __typeof__(&fn) original = dlsym(RTLD_NEXT, #fn); \
    if (!original) return 0; \
    if (!in_shell || reading || external_scroll || vertical == 1.0 || \
        axis != LIBINPUT_POINTER_AXIS_SCROLL_VERTICAL) return original(ev,axis); \
    reading = 1; \
    double result = original(ev,axis); \
    struct libinput_device *dev = libinput_event_get_device(libinput_event_pointer_get_base_event(ev)); \
    if (dev && libinput_device_get_id_vendor(dev)==0x093a && \
        libinput_device_get_id_product(dev)==0x1343 && libinput_device_config_tap_get_finger_count(dev)>0) \
        result *= vertical; \
    reading = 0; \
    return result; \
}
WRAP_SCROLL(libinput_event_pointer_get_scroll_value)
WRAP_SCROLL(libinput_event_pointer_get_axis_value)
