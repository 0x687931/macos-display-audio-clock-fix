/*
 * Experimental workaround for unstable macOS display audio clocks.
 *
 * Creates a public CoreAudio aggregate device whose clock comes from the
 * built-in speakers while the selected display-audio endpoint is drift
 * corrected. The display endpoint is first so stereo clients use channels 1-2.
 */

#include <CoreAudio/AudioHardware.h>
#include <CoreFoundation/CoreFoundation.h>

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define FIX_NAME "Clocked Display Audio"
#define FIX_UID "org.opensource.macos-display-audio-clock-fix"
#define CLOCK_UID "BuiltInSpeakerDevice"

typedef struct {
    AudioDeviceID id;
    char name[256];
    char uid[256];
    UInt32 output_channels;
    Float64 sample_rate;
} Device;

static AudioObjectPropertyAddress property(
    AudioObjectPropertySelector selector,
    AudioObjectPropertyScope scope
) {
    return (AudioObjectPropertyAddress){
        .mSelector = selector,
        .mScope = scope,
        .mElement = kAudioObjectPropertyElementMain,
    };
}

static void fourcc(OSStatus status, char output[5]) {
    UInt32 value = CFSwapInt32HostToBig((UInt32)status);
    memcpy(output, &value, 4);
    for (int index = 0; index < 4; ++index) {
        if (output[index] < 0x20 || output[index] > 0x7e) {
            output[index] = '.';
        }
    }
    output[4] = '\0';
}

static int report_status(const char *operation, OSStatus status) {
    char text[5];
    fourcc(status, text);
    fprintf(
        stderr,
        "error: %s failed: OSStatus %d (%s)\n",
        operation,
        (int)status,
        text
    );
    return 1;
}

static bool copy_string_property(
    AudioObjectID object,
    AudioObjectPropertySelector selector,
    char *output,
    size_t output_size
) {
    AudioObjectPropertyAddress address = property(
        selector,
        kAudioObjectPropertyScopeGlobal
    );
    CFStringRef value = NULL;
    UInt32 size = sizeof(value);
    if (AudioObjectGetPropertyData(
            object, &address, 0, NULL, &size, &value
        ) != noErr || value == NULL) {
        return false;
    }
    bool copied = CFStringGetCString(
        value,
        output,
        (CFIndex)output_size,
        kCFStringEncodingUTF8
    );
    CFRelease(value);
    return copied;
}

static CFTypeRef copy_cf_property(
    AudioObjectID object,
    AudioObjectPropertySelector selector
) {
    AudioObjectPropertyAddress address = property(
        selector,
        kAudioObjectPropertyScopeGlobal
    );
    CFTypeRef value = NULL;
    UInt32 size = sizeof(value);
    if (AudioObjectGetPropertyData(
            object, &address, 0, NULL, &size, &value
        ) != noErr) {
        return NULL;
    }
    return value;
}

static UInt32 output_channels(AudioDeviceID device) {
    AudioObjectPropertyAddress address = property(
        kAudioDevicePropertyStreamConfiguration,
        kAudioDevicePropertyScopeOutput
    );
    UInt32 size = 0;
    if (AudioObjectGetPropertyDataSize(
            device, &address, 0, NULL, &size
        ) != noErr || size == 0) {
        return 0;
    }
    AudioBufferList *buffers = malloc(size);
    if (buffers == NULL) {
        return 0;
    }
    UInt32 channels = 0;
    if (AudioObjectGetPropertyData(
            device, &address, 0, NULL, &size, buffers
        ) == noErr) {
        for (UInt32 index = 0; index < buffers->mNumberBuffers; ++index) {
            channels += buffers->mBuffers[index].mNumberChannels;
        }
    }
    free(buffers);
    return channels;
}

static Device device_info(AudioDeviceID id) {
    Device result = {.id = id};
    copy_string_property(
        id, kAudioObjectPropertyName, result.name, sizeof(result.name)
    );
    copy_string_property(
        id, kAudioDevicePropertyDeviceUID, result.uid, sizeof(result.uid)
    );
    result.output_channels = output_channels(id);
    AudioObjectPropertyAddress address = property(
        kAudioDevicePropertyNominalSampleRate,
        kAudioObjectPropertyScopeGlobal
    );
    UInt32 size = sizeof(result.sample_rate);
    AudioObjectGetPropertyData(
        id, &address, 0, NULL, &size, &result.sample_rate
    );
    return result;
}

static Device *copy_devices(UInt32 *count) {
    AudioObjectPropertyAddress address = property(
        kAudioHardwarePropertyDevices,
        kAudioObjectPropertyScopeGlobal
    );
    UInt32 size = 0;
    if (AudioObjectGetPropertyDataSize(
            kAudioObjectSystemObject, &address, 0, NULL, &size
        ) != noErr || size == 0) {
        return NULL;
    }
    UInt32 device_count = size / sizeof(AudioDeviceID);
    AudioDeviceID *ids = malloc(size);
    Device *devices = calloc(device_count, sizeof(Device));
    if (ids == NULL || devices == NULL) {
        free(ids);
        free(devices);
        return NULL;
    }
    if (AudioObjectGetPropertyData(
            kAudioObjectSystemObject, &address, 0, NULL, &size, ids
        ) != noErr) {
        free(ids);
        free(devices);
        return NULL;
    }
    for (UInt32 index = 0; index < device_count; ++index) {
        devices[index] = device_info(ids[index]);
    }
    free(ids);
    *count = device_count;
    return devices;
}

static const Device *find_device(
    const Device *devices,
    UInt32 count,
    const char *uid
) {
    for (UInt32 index = 0; index < count; ++index) {
        if (strcmp(devices[index].uid, uid) == 0) {
            return &devices[index];
        }
    }
    return NULL;
}

static AudioDeviceID default_output(void) {
    AudioObjectPropertyAddress address = property(
        kAudioHardwarePropertyDefaultOutputDevice,
        kAudioObjectPropertyScopeGlobal
    );
    AudioDeviceID result = kAudioObjectUnknown;
    UInt32 size = sizeof(result);
    if (AudioObjectGetPropertyData(
            kAudioObjectSystemObject, &address, 0, NULL, &size, &result
        ) != noErr) {
        return kAudioObjectUnknown;
    }
    return result;
}

static void print_device(const Device *device, AudioDeviceID selected) {
    printf(
        "name=\"%s\" uid=\"%s\" rate=%.0f channels=%u%s\n",
        device->name,
        device->uid,
        device->sample_rate,
        device->output_channels,
        device->id == selected ? " default-output" : ""
    );
}

static int list_devices(void) {
    UInt32 count = 0;
    Device *devices = copy_devices(&count);
    if (devices == NULL) {
        fputs("error: unable to enumerate CoreAudio devices\n", stderr);
        return 1;
    }
    AudioDeviceID selected = default_output();
    for (UInt32 index = 0; index < count; ++index) {
        if (devices[index].output_channels > 0) {
            print_device(&devices[index], selected);
        }
    }
    free(devices);
    return 0;
}

static bool aggregate_target_uid(
    AudioDeviceID aggregate,
    char *output,
    size_t output_size
) {
    output[0] = '\0';
    CFTypeRef value = copy_cf_property(
        aggregate,
        kAudioAggregateDevicePropertyComposition
    );
    if (value == NULL || CFGetTypeID(value) != CFDictionaryGetTypeID()) {
        if (value != NULL) {
            CFRelease(value);
        }
        return false;
    }
    CFDictionaryRef composition = (CFDictionaryRef)value;
    CFTypeRef list_value = CFDictionaryGetValue(
        composition,
        CFSTR(kAudioAggregateDeviceSubDeviceListKey)
    );
    bool copied = false;
    if (list_value != NULL &&
        CFGetTypeID(list_value) == CFArrayGetTypeID() &&
        CFArrayGetCount((CFArrayRef)list_value) > 0) {
        CFTypeRef first = CFArrayGetValueAtIndex((CFArrayRef)list_value, 0);
        if (first != NULL && CFGetTypeID(first) == CFDictionaryGetTypeID()) {
            CFTypeRef uid = CFDictionaryGetValue(
                (CFDictionaryRef)first,
                CFSTR(kAudioSubDeviceUIDKey)
            );
            if (uid != NULL && CFGetTypeID(uid) == CFStringGetTypeID()) {
                copied = CFStringGetCString(
                    (CFStringRef)uid,
                    output,
                    (CFIndex)output_size,
                    kCFStringEncodingUTF8
                );
            }
        }
    }
    CFRelease(value);
    return copied;
}

static CFDictionaryRef subdevice_description(CFStringRef uid, int drift) {
    int quality = (int)kAudioAggregateDriftCompensationMaxQuality;
    CFNumberRef drift_value = CFNumberCreate(
        kCFAllocatorDefault, kCFNumberIntType, &drift
    );
    CFNumberRef quality_value = CFNumberCreate(
        kCFAllocatorDefault, kCFNumberIntType, &quality
    );
    const void *keys[] = {
        CFSTR(kAudioSubDeviceUIDKey),
        CFSTR(kAudioSubDeviceDriftCompensationKey),
        CFSTR(kAudioSubDeviceDriftCompensationQualityKey),
    };
    const void *values[] = {uid, drift_value, quality_value};
    CFDictionaryRef result = CFDictionaryCreate(
        kCFAllocatorDefault,
        keys,
        values,
        3,
        &kCFTypeDictionaryKeyCallBacks,
        &kCFTypeDictionaryValueCallBacks
    );
    CFRelease(quality_value);
    CFRelease(drift_value);
    return result;
}

static int create_fix(const char *target_uid) {
    UInt32 count = 0;
    Device *devices = copy_devices(&count);
    if (devices == NULL) {
        fputs("error: unable to enumerate CoreAudio devices\n", stderr);
        return 1;
    }
    const Device *existing = find_device(devices, count, FIX_UID);
    if (existing != NULL) {
        char configured_uid[256];
        bool matches = aggregate_target_uid(
            existing->id, configured_uid, sizeof(configured_uid)
        ) && strcmp(configured_uid, target_uid) == 0;
        if (matches) {
            printf("Already configured for %s.\n", target_uid);
            free(devices);
            return 0;
        }
        fprintf(
            stderr,
            "error: fix already targets %s; remove it before rebinding\n",
            configured_uid[0] == '\0' ? "an unknown device" : configured_uid
        );
        free(devices);
        return 1;
    }
    const Device *clock = find_device(devices, count, CLOCK_UID);
    const Device *target = find_device(devices, count, target_uid);
    if (clock == NULL || clock->output_channels == 0) {
        free(devices);
        fputs("error: built-in speaker clock is unavailable\n", stderr);
        return 1;
    }
    if (target == NULL || target->output_channels == 0) {
        free(devices);
        fprintf(stderr, "error: display output is unavailable: %s\n", target_uid);
        return 1;
    }
    if (clock->sample_rate != 48000.0 || target->sample_rate != 48000.0) {
        fprintf(
            stderr,
            "error: both outputs must be 48000 Hz (built-in %.0f, display %.0f)\n",
            clock->sample_rate,
            target->sample_rate
        );
        free(devices);
        return 1;
    }
    free(devices);

    CFStringRef target_cf = CFStringCreateWithCString(
        kCFAllocatorDefault,
        target_uid,
        kCFStringEncodingUTF8
    );
    if (target_cf == NULL) {
        fputs("error: unable to encode display UID\n", stderr);
        return 1;
    }
    CFStringRef clock_cf = CFSTR(CLOCK_UID);
    CFDictionaryRef target_description = subdevice_description(target_cf, 1);
    CFDictionaryRef clock_description = subdevice_description(clock_cf, 0);
    const void *subdevice_values[] = {
        target_description,
        clock_description,
    };
    CFArrayRef subdevices = CFArrayCreate(
        kCFAllocatorDefault,
        subdevice_values,
        2,
        &kCFTypeArrayCallBacks
    );
    int public_device = 0;
    int stacked = 0;
    CFNumberRef private_value = CFNumberCreate(
        kCFAllocatorDefault, kCFNumberIntType, &public_device
    );
    CFNumberRef stacked_value = CFNumberCreate(
        kCFAllocatorDefault, kCFNumberIntType, &stacked
    );
    const void *keys[] = {
        CFSTR(kAudioAggregateDeviceUIDKey),
        CFSTR(kAudioAggregateDeviceNameKey),
        CFSTR(kAudioAggregateDeviceSubDeviceListKey),
        CFSTR(kAudioAggregateDeviceMainSubDeviceKey),
        CFSTR(kAudioAggregateDeviceIsPrivateKey),
        CFSTR(kAudioAggregateDeviceIsStackedKey),
    };
    const void *values[] = {
        CFSTR(FIX_UID),
        CFSTR(FIX_NAME),
        subdevices,
        clock_cf,
        private_value,
        stacked_value,
    };
    CFDictionaryRef description = CFDictionaryCreate(
        kCFAllocatorDefault,
        keys,
        values,
        6,
        &kCFTypeDictionaryKeyCallBacks,
        &kCFTypeDictionaryValueCallBacks
    );

    AudioDeviceID aggregate = kAudioObjectUnknown;
    OSStatus status = AudioHardwareCreateAggregateDevice(description, &aggregate);
    CFRelease(description);
    CFRelease(stacked_value);
    CFRelease(private_value);
    CFRelease(subdevices);
    CFRelease(clock_description);
    CFRelease(target_description);
    CFRelease(target_cf);
    if (status != noErr) {
        return report_status("create aggregate device", status);
    }
    usleep(250000);
    printf("Created \"%s\" for %s.\n", FIX_NAME, target_uid);
    return 0;
}

static int select_output(const char *uid) {
    UInt32 count = 0;
    Device *devices = copy_devices(&count);
    if (devices == NULL) {
        fputs("error: unable to enumerate CoreAudio devices\n", stderr);
        return 1;
    }
    const Device *wanted = find_device(devices, count, uid);
    Device previous = device_info(default_output());
    if (wanted == NULL || wanted->output_channels == 0) {
        free(devices);
        fprintf(stderr, "error: output UID is unavailable: %s\n", uid);
        return 1;
    }
    AudioDeviceID wanted_id = wanted->id;
    char wanted_name[256];
    snprintf(wanted_name, sizeof(wanted_name), "%s", wanted->name);
    free(devices);

    AudioObjectPropertyAddress address = property(
        kAudioHardwarePropertyDefaultOutputDevice,
        kAudioObjectPropertyScopeGlobal
    );
    OSStatus status = AudioObjectSetPropertyData(
        kAudioObjectSystemObject,
        &address,
        0,
        NULL,
        sizeof(wanted_id),
        &wanted_id
    );
    if (status != noErr) {
        return report_status("select default output", status);
    }
    printf("Selected \"%s\".\n", wanted_name);
    if (previous.uid[0] != '\0') {
        printf("Rollback: display-audio-fix select '%s'\n", previous.uid);
    }
    return 0;
}

static int status_fix(void) {
    UInt32 count = 0;
    Device *devices = copy_devices(&count);
    if (devices == NULL) {
        fputs("error: unable to enumerate CoreAudio devices\n", stderr);
        return 1;
    }
    const Device *fix = find_device(devices, count, FIX_UID);
    if (fix == NULL) {
        free(devices);
        puts("absent");
        return 2;
    }
    print_device(fix, default_output());
    char clock_uid[256] = {0};
    copy_string_property(
        fix->id,
        kAudioAggregateDevicePropertyMainSubDevice,
        clock_uid,
        sizeof(clock_uid)
    );
    char target_uid[256] = {0};
    aggregate_target_uid(fix->id, target_uid, sizeof(target_uid));
    printf("clock-uid=\"%s\"\n", clock_uid);
    printf("display-uid=\"%s\" drift-correction=enabled\n", target_uid);
    free(devices);
    return 0;
}

static int destroy_fix(void) {
    UInt32 count = 0;
    Device *devices = copy_devices(&count);
    if (devices == NULL) {
        fputs("error: unable to enumerate CoreAudio devices\n", stderr);
        return 1;
    }
    const Device *fix = find_device(devices, count, FIX_UID);
    if (fix == NULL) {
        free(devices);
        puts("Already absent.");
        return 0;
    }
    AudioDeviceID fix_id = fix->id;
    if (default_output() == fix_id) {
        free(devices);
        fputs(
            "error: fix is selected; select another output before removing it\n",
            stderr
        );
        return 1;
    }
    free(devices);
    OSStatus status = AudioHardwareDestroyAggregateDevice(fix_id);
    if (status != noErr) {
        return report_status("destroy aggregate device", status);
    }
    printf("Destroyed \"%s\".\n", FIX_NAME);
    return 0;
}

static void usage(FILE *stream, const char *program) {
    fprintf(
        stream,
        "Usage:\n"
        "  %s list\n"
        "  %s create DISPLAY_UID\n"
        "  %s status\n"
        "  %s activate\n"
        "  %s select OUTPUT_UID\n"
        "  %s destroy\n",
        program,
        program,
        program,
        program,
        program,
        program
    );
}

int main(int argc, char **argv) {
    if (argc == 2 && strcmp(argv[1], "list") == 0) {
        return list_devices();
    }
    if (argc == 3 && strcmp(argv[1], "create") == 0) {
        return create_fix(argv[2]);
    }
    if (argc == 2 && strcmp(argv[1], "status") == 0) {
        return status_fix();
    }
    if (argc == 2 && strcmp(argv[1], "activate") == 0) {
        return select_output(FIX_UID);
    }
    if (argc == 3 && strcmp(argv[1], "select") == 0) {
        return select_output(argv[2]);
    }
    if (argc == 2 && strcmp(argv[1], "destroy") == 0) {
        return destroy_fix();
    }
    if (argc == 2 &&
        (strcmp(argv[1], "help") == 0 || strcmp(argv[1], "--help") == 0)) {
        usage(stdout, argv[0]);
        return 0;
    }
    usage(stderr, argv[0]);
    return 2;
}
