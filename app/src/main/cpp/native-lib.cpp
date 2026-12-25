#include <jni.h>
#include <android/native_window.h>
#include <android/native_window_jni.h>
#include <dlfcn.h>
#include <cstring>
#include <cstdint>
#include <string>
#include <fstream>
#include <cstdarg>
#include <cstdio>
#include <vector>
#include <mutex>
#include <sstream>
#include <dirent.h>
#include <sys/stat.h>
#include <strings.h>
#include <atomic>
#include "libretro.h"

namespace {
void* core = nullptr;
ANativeWindow* windowHandle = nullptr;
std::string systemPath, savePath, lastError = "Core not loaded";
std::string coreLogMessage;
std::string coreName, coreVersion, coreExtensions, lastGamePath;
bool coreNeedsFullPath = false;
std::string selectedBiosName;

bool validBiosFile(const std::string& path) {
    struct stat st{};
    if (stat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode) ||
        (st.st_size != 512 * 1024 && st.st_size != 4 * 1024 * 1024)) return false;
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    unsigned char header[0x12c + 13]{};
    in.read(reinterpret_cast<char*>(header), sizeof(header));
    if (in.gcount() != static_cast<std::streamsize>(sizeof(header))) return false;
    static const unsigned char signature[] = {0x00, 0x08, 0x3c, 0x3f};
    return std::memcmp(header + 1, signature, sizeof(signature)) == 0 ||
        std::memcmp(header + 0x12c, "PS compatible", 13) == 0;
}

void selectSystemBios(const std::string& directory) {
    selectedBiosName.clear();
    DIR* dir = opendir(directory.c_str());
    if (!dir) return;
    std::vector<std::string> names;
    while (dirent* entry = readdir(dir)) {
        std::string name = entry->d_name;
        if (name.empty() || name[0] == '.' || name.size() >= 31 ||
            name.find('|') != std::string::npos || name.find('"') != std::string::npos) continue;
        names.push_back(name);
    }
    closedir(dir);

    static const char* preferred[] = {
        "scph5501.bin", "scph5502.bin", "scph5500.bin",
        "psxonpsp660.bin", "scph101.bin", "scph7001.bin", "scph1001.bin"
    };
    for (const char* wanted : preferred) {
        for (const auto& name : names) {
            if (strcasecmp(name.c_str(), wanted) == 0 &&
                validBiosFile(directory + "/" + name)) {
                selectedBiosName = name;
                return;
            }
        }
    }
    for (const auto& name : names) {
        if (validBiosFile(directory + "/" + name)) {
            selectedBiosName = name;
            return;
        }
    }
}

void coreLog(enum retro_log_level level, const char* format, ...) {
    char buffer[2048];
    va_list args;
    va_start(args, format);
    std::vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    if (coreLogMessage.size() < 12000) {
        coreLogMessage += buffer;
        if (coreLogMessage.empty() || coreLogMessage.back() != '\n') coreLogMessage += '\n';
        if (coreLogMessage.size() > 12000) coreLogMessage.resize(12000);
    }
}
bool gameLoaded = false;
bool coreInitialized = false;
std::atomic<uint16_t> pressedButtons{0};
std::atomic<uint64_t> runFrameCount{0}, videoCallbackCount{0}, renderedFrameCount{0}, videoLockFailures{0};
std::atomic<uint64_t> nullFrameCount{0}, hwFrameCount{0}, noWindowFrameCount{0}, zeroSizeFrameCount{0};
std::atomic<uint64_t> badPitchFrameCount{0}, badBufferFormatCount{0}, badStrideCount{0};
std::atomic<unsigned> lastVideoWidth{0}, lastVideoHeight{0}, lastVideoPitch{0};
std::atomic<int> lastWindowWidth{0}, lastWindowHeight{0}, lastWindowFormat{0}, geometryResult{999};
std::atomic<uint32_t> firstPixelSample{0}, centerPixelSample{0}, lastPixelSample{0};
std::atomic<uint64_t> nonBlackSourceFrames{0}, duplicateRedrawCount{0}, cachedFrameFailures{0};
std::atomic<uint64_t> nonNullFrameCount{0}, changedFrameCount{0}, lastFrameHash{0};
std::atomic<uint64_t> lastNonBlackPixels{0}, lastAverageLuma{0};
std::atomic<unsigned> lastMaxLuma{0};
uint64_t previousFrameHash = 0;
bool hasPreviousFrameHash = false;
std::vector<uint8_t> cachedFrame;
size_t cachedPitch = 0;
unsigned cachedWidth = 0, cachedHeight = 0;
retro_pixel_format cachedPixelFormat = RETRO_PIXEL_FORMAT_RGB565;
unsigned videoWidth = 320, videoHeight = 240;
retro_pixel_format pixelFormat = RETRO_PIXEL_FORMAT_XRGB8888;
std::mutex stateMutex;

using ApiVersionFn = unsigned (*)();
using SetEnvironmentFn = void (*)(retro_environment_t);
using SetVideoFn = void (*)(retro_video_refresh_t);
using SetAudioFn = void (*)(retro_audio_sample_t);
using SetAudioBatchFn = void (*)(retro_audio_sample_batch_t);
using SetInputPollFn = void (*)(retro_input_poll_t);
using SetInputStateFn = void (*)(retro_input_state_t);
using InitCoreFn = void (*)();
using DeinitCoreFn = void (*)();
using GetSystemInfoFn = void (*)(retro_system_info*);
using LoadGameFn = bool (*)(const retro_game_info*);
using UnloadGameFn = void (*)();
using RunFrameFn = void (*)();
using SerializeSizeFn = size_t (*)();
using SerializeFn = bool (*)(void*, size_t);
using UnserializeFn = bool (*)(const void*, size_t);

ApiVersionFn apiVersion = nullptr;
SetEnvironmentFn setEnvironment = nullptr;
SetVideoFn setVideo = nullptr;
SetAudioFn setAudio = nullptr;
SetAudioBatchFn setAudioBatch = nullptr;
SetInputPollFn setInputPoll = nullptr;
SetInputStateFn setInputState = nullptr;
InitCoreFn initCore = nullptr;
DeinitCoreFn deinitCore = nullptr;
GetSystemInfoFn getSystemInfo = nullptr;
LoadGameFn loadGame = nullptr;
UnloadGameFn unloadGame = nullptr;
RunFrameFn runFrame = nullptr;
SerializeSizeFn serializeSize = nullptr;
SerializeFn serializeState = nullptr;
UnserializeFn unserializeState = nullptr;
bool environment(unsigned cmd, void* data) {
    switch (cmd) {
        case RETRO_ENVIRONMENT_GET_LOG_INTERFACE: {
            auto* callback = static_cast<retro_log_callback*>(data);
            callback->log = coreLog;
            return true;
        }
        case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: {
            auto fmt = *static_cast<retro_pixel_format*>(data);
            if (fmt != RETRO_PIXEL_FORMAT_XRGB8888 && fmt != RETRO_PIXEL_FORMAT_RGB565)
                return false;
            pixelFormat = fmt;
            return true;
        }
        case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
            *static_cast<const char**>(data) = systemPath.c_str();
            return true;
        case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
            *static_cast<const char**>(data) = savePath.c_str();
            return true;
        case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION: {
            *static_cast<unsigned*>(data) = 2;
            return true;
        }
        case RETRO_ENVIRONMENT_GET_VARIABLE: {
            if (!data) return true;
            auto* variable = static_cast<retro_variable*>(data);
            if (!variable->key) {
                variable->value = nullptr;
                return true;
            }
            // NEXUS currently exposes safe upstream defaults. In particular,
            // "auto" makes PCSX-ReARMed scan the imported system directory
            // for supported PlayStation BIOS images during core startup.
            if (std::strcmp(variable->key, "pcsx_rearmed_bios") == 0) {
                variable->value = selectedBiosName.empty() ? "auto" : selectedBiosName.c_str();
                return true;
            }
            struct DefaultOption { const char* key; const char* value; };
            static const DefaultOption defaults[] = {
                {"pcsx_rearmed_bios", "auto"},
                {"pcsx_rearmed_region", "auto"},
                {"pcsx_rearmed_show_bios_bootlogo", "disabled"},
                {"pcsx_rearmed_rgb32_output", "enabled"},
                {"pcsx_rearmed_memcard1", "libretro"},
                {"pcsx_rearmed_memcard2", "shared"},
                {"pcsx_rearmed_multitap", "disabled"},
                {"pcsx_rearmed_frameskip_type", "disabled"},
                {"pcsx_rearmed_frameskip_threshold", "33"},
                {"pcsx_rearmed_frameskip_interval", "3"},
                {"pcsx_rearmed_negcon_deadzone", "0"},
                {"pcsx_rearmed_negcon_response", "linear"},
                {"pcsx_rearmed_analog_axis_modifier", "square"}
            };
            variable->value = nullptr;
            for (const auto& option : defaults) {
                if (std::strcmp(variable->key, option.key) == 0) {
                    variable->value = option.value;
                    return true;
                }
            }
            return false;
        }
        case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
            if (data) *static_cast<bool*>(data) = false;
            return true;
        case RETRO_ENVIRONMENT_SET_VARIABLES:
        case RETRO_ENVIRONMENT_SET_CORE_OPTIONS:
        case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_INTL:
        case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2:
        case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2_INTL:
        case RETRO_ENVIRONMENT_SET_CONTROLLER_INFO:
        case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS:
        case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_UPDATE_DISPLAY_CALLBACK:
        case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY:
        case RETRO_ENVIRONMENT_SET_MINIMUM_AUDIO_LATENCY:
            // Registration is acknowledged; the initial frontend intentionally
            // uses fixed defaults until a native settings screen is added.
            return true;
        case RETRO_ENVIRONMENT_GET_CAN_DUPE:
            *static_cast<bool*>(data) = true;
            return true;
        default:
            return false;
    }
}

bool renderPixels(const uint8_t* source, unsigned width, unsigned height,
                  size_t pitch, retro_pixel_format format) {
    if (!source || !windowHandle) return false;
    ANativeWindow_Buffer buffer{};
    if (ANativeWindow_lock(windowHandle, &buffer, nullptr) != 0) {
        ++videoLockFailures;
        return false;
    }
    lastWindowWidth.store(buffer.width);
    lastWindowHeight.store(buffer.height);
    lastWindowFormat.store(buffer.format);
    if (buffer.format != WINDOW_FORMAT_RGBA_8888) {
        ANativeWindow_unlockAndPost(windowHandle);
        ++badBufferFormatCount;
        return false;
    }
    if (buffer.stride < buffer.width || buffer.width <= 0 || buffer.height <= 0) {
        ANativeWindow_unlockAndPost(windowHandle);
        ++badStrideCount;
        return false;
    }
    auto* dst = static_cast<uint32_t*>(buffer.bits);
    const int dstW = buffer.width, dstH = buffer.height;
    for (int y = 0; y < dstH; ++y) {
        unsigned sy = static_cast<unsigned>((uint64_t)y * height / dstH);
        const auto* srcRow = source + static_cast<size_t>(sy) * pitch;
        for (int x = 0; x < dstW; ++x) {
            unsigned sx = static_cast<unsigned>((uint64_t)x * width / dstW);
            uint8_t r=0,g=0,b=0;
            if (format == RETRO_PIXEL_FORMAT_RGB565) {
                uint16_t px;
                std::memcpy(&px, srcRow + static_cast<size_t>(sx) * 2, 2);
                r = static_cast<uint8_t>(((px >> 11) & 31) * 255 / 31);
                g = static_cast<uint8_t>(((px >> 5) & 63) * 255 / 63);
                b = static_cast<uint8_t>((px & 31) * 255 / 31);
            } else {
                uint32_t px;
                std::memcpy(&px, srcRow + static_cast<size_t>(sx) * 4, 4);
                r = (px >> 16) & 255; g = (px >> 8) & 255; b = px & 255;
            }
            // Android RGBA_8888 is byte-ordered R,G,B,A on little-endian ARM.
            dst[y * buffer.stride + x] = uint32_t(r) | (uint32_t(g) << 8) |
                                         (uint32_t(b) << 16) | 0xFF000000u;
        }
    }
    ANativeWindow_unlockAndPost(windowHandle);
    ++renderedFrameCount;
    return true;
}

void videoRefresh(const void* data, unsigned width, unsigned height, size_t pitch) {
    ++videoCallbackCount;
    if (data == RETRO_HW_FRAME_BUFFER_VALID) { ++hwFrameCount; return; }
    if (!data) {
        ++nullFrameCount;
        if (!cachedFrame.empty() &&
            renderPixels(cachedFrame.data(), cachedWidth, cachedHeight, cachedPitch, cachedPixelFormat)) {
            ++duplicateRedrawCount;
        } else if (cachedFrame.empty()) {
            ++cachedFrameFailures;
        }
        return;
    }
    if (!windowHandle) { ++noWindowFrameCount; return; }
    if (width == 0 || height == 0) { ++zeroSizeFrameCount; return; }

    const size_t bytesPerPixel = pixelFormat == RETRO_PIXEL_FORMAT_RGB565 ? 2u : 4u;
    if (pitch < static_cast<size_t>(width) * bytesPerPixel ||
        height > (64u * 1024u * 1024u) / pitch) {
        ++badPitchFrameCount;
        return;
    }
    videoWidth = width; videoHeight = height;
    lastVideoWidth.store(width); lastVideoHeight.store(height);
    lastVideoPitch.store(static_cast<unsigned>(pitch));

    auto sample = [&](unsigned x, unsigned y) -> uint32_t {
        const auto* row = static_cast<const uint8_t*>(data) + static_cast<size_t>(y) * pitch;
        if (pixelFormat == RETRO_PIXEL_FORMAT_RGB565) {
            uint16_t px = 0;
            std::memcpy(&px, row + static_cast<size_t>(x) * 2, 2);
            uint8_t r = static_cast<uint8_t>(((px >> 11) & 31) * 255 / 31);
            uint8_t g = static_cast<uint8_t>(((px >> 5) & 63) * 255 / 63);
            uint8_t b = static_cast<uint8_t>((px & 31) * 255 / 31);
            return (uint32_t(r) << 16) | (uint32_t(g) << 8) | b;
        }
        uint32_t px = 0;
        std::memcpy(&px, row + static_cast<size_t>(x) * 4, 4);
        return px & 0x00FFFFFFu;
    };
    const uint32_t first = sample(0, 0);
    const uint32_t center = sample(width / 2, height / 2);
    const uint32_t last = sample(width - 1, height - 1);

    // Inspect the complete source frame, not just three corner/center samples.
    const auto* rawFrame = static_cast<const uint8_t*>(data);
    const size_t frameBytes = pitch * static_cast<size_t>(height);
    uint64_t hash = 1469598103934665603ull;
    for (size_t i = 0; i < frameBytes; ++i) {
        hash ^= rawFrame[i];
        hash *= 1099511628211ull;
    }
    uint64_t nonBlackPixels = 0, lumaSum = 0;
    unsigned maxLuma = 0;
    for (unsigned y = 0; y < height; ++y) {
        const uint8_t* row = rawFrame + static_cast<size_t>(y) * pitch;
        for (unsigned x = 0; x < width; ++x) {
            unsigned r=0, g=0, b=0;
            if (pixelFormat == RETRO_PIXEL_FORMAT_RGB565) {
                uint16_t px=0;
                std::memcpy(&px, row + static_cast<size_t>(x)*2, 2);
                r=((px>>11)&31)*255/31; g=((px>>5)&63)*255/63; b=(px&31)*255/31;
            } else {
                uint32_t px=0;
                std::memcpy(&px, row + static_cast<size_t>(x)*4, 4);
                r=(px>>16)&255; g=(px>>8)&255; b=px&255;
            }
            const unsigned luma=(77*r+150*g+29*b)>>8;
            if (r>8 || g>8 || b>8) ++nonBlackPixels;
            lumaSum += luma;
            if (luma > maxLuma) maxLuma=luma;
        }
    }
    ++nonNullFrameCount;
    if (!hasPreviousFrameHash || hash != previousFrameHash) ++changedFrameCount;
    previousFrameHash = hash;
    hasPreviousFrameHash = true;
    lastFrameHash.store(hash);
    lastNonBlackPixels.store(nonBlackPixels);
    lastAverageLuma.store(lumaSum / (static_cast<uint64_t>(width) * height));
    lastMaxLuma.store(maxLuma);
    firstPixelSample.store(first);
    centerPixelSample.store(center);
    lastPixelSample.store(last);
    if (first || center || last) ++nonBlackSourceFrames;

    cachedFrame.assign(rawFrame, rawFrame + frameBytes);
    cachedPitch = pitch;
    cachedWidth = width;
    cachedHeight = height;
    cachedPixelFormat = pixelFormat;
    renderPixels(cachedFrame.data(), cachedWidth, cachedHeight, cachedPitch, cachedPixelFormat);
}
void audioSample(int16_t, int16_t) {}
size_t audioBatch(const int16_t*, size_t frames) { return frames; }
void inputPoll() {}
int16_t inputState(unsigned port, unsigned device, unsigned, unsigned id) {
    if (port != 0 || device != RETRO_DEVICE_JOYPAD || id > RETRO_DEVICE_ID_JOYPAD_R3) return 0;
    return (pressedButtons.load() & (1u << id)) ? 1 : 0;
}

template<typename T> bool symbol(T& out, const char* name) {
    out = reinterpret_cast<T>(dlsym(core, name));
    if (!out) { lastError = std::string("Missing Libretro symbol: ") + name; return false; }
    return true;
}
void closeCore() {
    cachedFrame.clear();
    cachedPitch = 0; cachedWidth = 0; cachedHeight = 0;
    if (gameLoaded && unloadGame) unloadGame();
    gameLoaded = false;
    if (coreInitialized && deinitCore) deinitCore();
    coreInitialized = false;
    if (core) dlclose(core);
    core = nullptr;
    apiVersion = nullptr;
    setEnvironment = nullptr;
    setVideo = nullptr;
    setAudio = nullptr;
    setAudioBatch = nullptr;
    setInputPoll = nullptr;
    setInputState = nullptr;
    initCore = nullptr;
    deinitCore = nullptr;
    getSystemInfo = nullptr;
    loadGame = nullptr;
    unloadGame = nullptr;
    runFrame = nullptr;
    serializeSize = nullptr;
    serializeState = nullptr;
    unserializeState = nullptr;
}
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_nexus_emu_EmulatorBridge_nativeVersion(JNIEnv* env, jobject) {
    return env->NewStringUTF("NEXUS Libretro Android Frontend");
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_nexus_emu_EmulatorBridge_coreStatus(JNIEnv* env, jobject) {
    std::lock_guard<std::mutex> lock(stateMutex);
    return env->NewStringUTF(lastError.c_str());
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_nexus_emu_EmulatorBridge_nativeLoadCore(JNIEnv* env, jobject, jstring path, jstring system, jstring saves) {
    std::lock_guard<std::mutex> lock(stateMutex);
    closeCore();
    const char* p = env->GetStringUTFChars(path, nullptr);
    const char* s = env->GetStringUTFChars(system, nullptr);
    const char* v = env->GetStringUTFChars(saves, nullptr);
    systemPath = s; savePath = v;
    selectSystemBios(systemPath);
    env->ReleaseStringUTFChars(system, s); env->ReleaseStringUTFChars(saves, v);
    core = dlopen(p, RTLD_NOW | RTLD_LOCAL);
    env->ReleaseStringUTFChars(path, p);
    if (!core) { const char* e = dlerror(); lastError = e ? e : "dlopen failed"; return JNI_FALSE; }
    if (!symbol(apiVersion, "retro_api_version") ||
        !symbol(setEnvironment, "retro_set_environment") ||
        !symbol(setVideo, "retro_set_video_refresh") ||
        !symbol(setAudio, "retro_set_audio_sample") ||
        !symbol(setAudioBatch, "retro_set_audio_sample_batch") ||
        !symbol(setInputPoll, "retro_set_input_poll") ||
        !symbol(setInputState, "retro_set_input_state") ||
        !symbol(initCore, "retro_init") ||
        !symbol(deinitCore, "retro_deinit") ||
        !symbol(getSystemInfo, "retro_get_system_info") ||
        !symbol(loadGame, "retro_load_game") ||
        !symbol(unloadGame, "retro_unload_game") ||
        !symbol(runFrame, "retro_run") ||
        !symbol(serializeSize, "retro_serialize_size") ||
        !symbol(serializeState, "retro_serialize") ||
        !symbol(unserializeState, "retro_unserialize")) { closeCore(); return JNI_FALSE; }
    if (apiVersion() != RETRO_API_VERSION) { lastError = "Libretro API version mismatch"; closeCore(); return JNI_FALSE; }
    coreLogMessage.clear();
    coreName.clear(); coreVersion.clear(); coreExtensions.clear(); lastGamePath.clear();
    coreNeedsFullPath = false;
    setEnvironment(environment);
    setVideo(videoRefresh); setAudio(audioSample); setAudioBatch(audioBatch);
    setInputPoll(inputPoll); setInputState(inputState);
    initCore();
    coreInitialized = true;
    retro_system_info info{};
    getSystemInfo(&info);
    coreName = info.library_name ? info.library_name : "Libretro";
    coreVersion = info.library_version ? info.library_version : "unknown";
    coreExtensions = info.valid_extensions ? info.valid_extensions : "unknown";
    coreNeedsFullPath = info.need_fullpath;
    lastError = std::string("Core ready: ") + coreName + " " + coreVersion;
    return JNI_TRUE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_nexus_emu_EmulatorBridge_nativeLoadGame(JNIEnv* env, jobject, jstring path) {
    std::lock_guard<std::mutex> lock(stateMutex);
    if (!core) { lastError = "Load the PS1 core first"; return JNI_FALSE; }
    if (gameLoaded) { unloadGame(); gameLoaded = false; }
    const char* p = env->GetStringUTFChars(path, nullptr);
    lastGamePath = p ? p : "";
    retro_game_info game{}; game.path = p;
    bool ok = loadGame(&game);
    env->ReleaseStringUTFChars(path, p);
    gameLoaded = ok;
    lastError = ok ? "Game loaded. Start emulation." :
        (coreLogMessage.empty() ? "Core rejected this game file (no core log)." : "PCSX-ReARMed: " + coreLogMessage);
    return ok ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_nexus_emu_EmulatorBridge_nativeDiagnostics(JNIEnv* env, jobject) {
    std::lock_guard<std::mutex> lock(stateMutex);
    std::ostringstream out;
    out << "Status: " << lastError << "\n";
    out << "Core: " << (core ? "loaded" : "not loaded") << "\n";
    out << "Core name/version: " << coreName << " " << coreVersion << "\n";
    out << "Extensions: " << coreExtensions << "\n";
    out << "Needs full path: " << (coreNeedsFullPath ? "yes" : "no") << "\n";
    out << "System directory: " << systemPath << "\n";
    out << "Game path: " << lastGamePath << "\n";
    out << "Frames run: " << runFrameCount.load() << "\n";
    out << "Video callbacks: " << videoCallbackCount.load() << "\n";
    out << "Rendered frames: " << renderedFrameCount.load() << "\n";
    out << "Video lock failures: " << videoLockFailures.load() << "\n";
    out << "Null/duplicate frames: " << nullFrameCount.load() << "\n";
    out << "Duplicate frames redrawn: " << duplicateRedrawCount.load() << "\n";
    out << "Duplicate redraws without cached frame: " << cachedFrameFailures.load() << "\n";
    out << "Non-black source sample frames: " << nonBlackSourceFrames.load() << "\n";
    out << "Non-null source frames: " << nonNullFrameCount.load() << "\n";
    out << "Changed source frames: " << changedFrameCount.load() << "\n";
    out << "Last source frame hash: " << std::hex << lastFrameHash.load() << std::dec << "\n";
    out << "Last frame non-black pixels: " << lastNonBlackPixels.load() << "\n";
    out << "Last frame average luma: " << lastAverageLuma.load() << "\n";
    out << "Last frame maximum luma: " << lastMaxLuma.load() << "\n";
    out << "Hardware-frame callbacks: " << hwFrameCount.load() << "\n";
    out << "Callbacks without Surface: " << noWindowFrameCount.load() << "\n";
    out << "Zero-size frames: " << zeroSizeFrameCount.load() << "\n";
    out << "Bad source pitch: " << badPitchFrameCount.load() << "\n";
    out << "Bad Android buffer format: " << badBufferFormatCount.load() << "\n";
    out << "Bad Android buffer stride/size: " << badStrideCount.load() << "\n";
    out << "Last video: " << lastVideoWidth.load() << "x" << lastVideoHeight.load() << " pitch=" << lastVideoPitch.load() << "\n";
    out << "Pixel format: " << (pixelFormat == RETRO_PIXEL_FORMAT_RGB565 ? "RGB565" : "XRGB8888") << "\n";
    out << "Android Surface: " << lastWindowWidth.load() << "x" << lastWindowHeight.load()
        << " format=" << lastWindowFormat.load() << " geometryResult=" << geometryResult.load() << "\n";
    out << "Latest source RGB samples: " << std::hex << firstPixelSample.load() << ", "
        << centerPixelSample.load() << ", " << lastPixelSample.load() << std::dec << "\n";
    if (!coreLogMessage.empty()) out << "PCSX-ReARMed log:\n" << coreLogMessage;
    else out << "PCSX-ReARMed log: (empty)\n";
    return env->NewStringUTF(out.str().c_str());
}

extern "C" JNIEXPORT void JNICALL
Java_com_nexus_emu_EmulatorBridge_nativeRunFrame(JNIEnv*, jobject) {
    std::lock_guard<std::mutex> lock(stateMutex);
    if (core && coreInitialized && gameLoaded && runFrame) { ++runFrameCount; runFrame(); }
}

extern "C" JNIEXPORT void JNICALL
Java_com_nexus_emu_EmulatorBridge_nativeSetSurface(JNIEnv* env, jobject, jobject surface) {
    std::lock_guard<std::mutex> lock(stateMutex);
    if (windowHandle) { ANativeWindow_release(windowHandle); windowHandle = nullptr; }
    if (surface) {
        windowHandle = ANativeWindow_fromSurface(env, surface);
        if (windowHandle) geometryResult.store(ANativeWindow_setBuffersGeometry(windowHandle, 0, 0, WINDOW_FORMAT_RGBA_8888));
    }
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_nexus_emu_EmulatorBridge_nativeSaveState(JNIEnv* env, jobject, jstring path) {
    std::lock_guard<std::mutex> lock(stateMutex);
    if (!core || !gameLoaded || !serializeSize || !serializeState) {
        lastError = "Load a game before saving state";
        return JNI_FALSE;
    }
    const size_t size = serializeSize();
    if (size == 0 || size > 128u * 1024u * 1024u) {
        lastError = "Core returned an invalid save-state size";
        return JNI_FALSE;
    }
    std::vector<uint8_t> bytes(size);
    if (!serializeState(bytes.data(), bytes.size())) {
        lastError = "The core could not serialize this game";
        return JNI_FALSE;
    }
    const char* rawPath = env->GetStringUTFChars(path, nullptr);
    if (!rawPath) return JNI_FALSE;
    std::string filePath(rawPath);
    env->ReleaseStringUTFChars(path, rawPath);
    std::ofstream out(filePath, std::ios::binary | std::ios::trunc);
    if (!out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))) {
        lastError = "Could not write save-state file";
        return JNI_FALSE;
    }
    lastError = "Save state saved";
    return JNI_TRUE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_nexus_emu_EmulatorBridge_nativeLoadState(JNIEnv* env, jobject, jstring path) {
    std::lock_guard<std::mutex> lock(stateMutex);
    if (!core || !gameLoaded || !serializeSize || !unserializeState) {
        lastError = "Load a game before loading a state";
        return JNI_FALSE;
    }
    const char* rawPath = env->GetStringUTFChars(path, nullptr);
    if (!rawPath) return JNI_FALSE;
    std::string filePath(rawPath);
    env->ReleaseStringUTFChars(path, rawPath);
    std::ifstream in(filePath, std::ios::binary | std::ios::ate);
    if (!in) { lastError = "Save-state file not found"; return JNI_FALSE; }
    const auto end = in.tellg();
    if (end <= 0 || static_cast<uint64_t>(end) > 128u * 1024u * 1024u) {
        lastError = "Invalid save-state file size";
        return JNI_FALSE;
    }
    std::vector<uint8_t> bytes(static_cast<size_t>(end));
    in.seekg(0, std::ios::beg);
    if (!in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))) {
        lastError = "Could not read save-state file";
        return JNI_FALSE;
    }
    if (!unserializeState(bytes.data(), bytes.size())) {
        lastError = "This save state is not compatible with the loaded game/core";
        return JNI_FALSE;
    }
    lastError = "Save state loaded";
    return JNI_TRUE;
}
extern "C" JNIEXPORT void JNICALL
Java_com_nexus_emu_EmulatorBridge_nativeStop(JNIEnv*, jobject) {
    std::lock_guard<std::mutex> lock(stateMutex);
    closeCore();
    lastError = "Emulation stopped";
}

extern "C" JNIEXPORT void JNICALL
Java_com_nexus_emu_EmulatorBridge_nativeSetButton(JNIEnv*, jobject, jint button, jboolean pressed) {
    static const unsigned mapping[14] = {
        RETRO_DEVICE_ID_JOYPAD_LEFT, RETRO_DEVICE_ID_JOYPAD_UP,
        RETRO_DEVICE_ID_JOYPAD_DOWN, RETRO_DEVICE_ID_JOYPAD_RIGHT,
        RETRO_DEVICE_ID_JOYPAD_SELECT, RETRO_DEVICE_ID_JOYPAD_START,
        RETRO_DEVICE_ID_JOYPAD_L, RETRO_DEVICE_ID_JOYPAD_L2,
        RETRO_DEVICE_ID_JOYPAD_Y, RETRO_DEVICE_ID_JOYPAD_B,
        RETRO_DEVICE_ID_JOYPAD_A, RETRO_DEVICE_ID_JOYPAD_X,
        RETRO_DEVICE_ID_JOYPAD_R, RETRO_DEVICE_ID_JOYPAD_R2
    };
    if (button < 0 || button >= 14) return;
    uint16_t mask = static_cast<uint16_t>(1u << mapping[button]);
    if (pressed) pressedButtons.fetch_or(mask);
    else pressedButtons.fetch_and(static_cast<uint16_t>(~mask));
}
