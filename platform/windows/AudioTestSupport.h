#pragma once

#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace audio_test {

// Hosted builders may have no playback endpoint. Skip only these device
// tests in that case. Every other initialization/playback error is a failure.
inline bool noOutputDevice() {
    const HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(initialized) && initialized != RPC_E_CHANGED_MODE) return false;
    HRESULT status;
    {
        Microsoft::WRL::ComPtr<IMMDeviceEnumerator> enumerator;
        status = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr,
                                  CLSCTX_ALL, IID_PPV_ARGS(&enumerator));
        if (SUCCEEDED(status)) {
            Microsoft::WRL::ComPtr<IMMDevice> device;
            status = enumerator->GetDefaultAudioEndpoint(eRender, eMultimedia, &device);
        }
    }
    if (SUCCEEDED(initialized)) CoUninitialize();
    if (status != HRESULT_FROM_WIN32(ERROR_NOT_FOUND) && status != AUDCLNT_E_SERVICE_NOT_RUNNING) {
        return false;
    }
    std::cout << "No default audio output endpoint (0x" << std::hex
              << static_cast<uint32_t>(status) << ")\n";
    return true;
}

template <typename T>
void writeLittle(std::ofstream& output, T value) {
    output.write(reinterpret_cast<const char*>(&value), sizeof(value));
}

inline std::filesystem::path makeSilentWav(uint32_t seconds = 1, uint32_t sampleRate = 44'100,
                                         int16_t marker = 0, uint32_t extraFrames = 0) {
    constexpr uint16_t channels = 2;
    constexpr uint16_t bits = 16;
    constexpr uint16_t blockAlign = channels * (bits / 8);
    const uint32_t dataBytes = (seconds * sampleRate + extraFrames) * blockAlign;
    const auto path = std::filesystem::temp_directory_path() /
        (L"crystune-smoke-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
         std::to_wstring(sampleRate) + L"-" + std::to_wstring(seconds) + L"-" +
         std::to_wstring(marker) + L"-" + std::to_wstring(extraFrames) + L".wav");
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output.write("RIFF", 4); writeLittle(output, 36u + dataBytes);
    output.write("WAVEfmt ", 8); writeLittle(output, 16u);
    writeLittle(output, uint16_t{1}); writeLittle(output, channels);
    writeLittle(output, sampleRate); writeLittle(output, sampleRate * blockAlign);
    writeLittle(output, blockAlign); writeLittle(output, bits);
    output.write("data", 4); writeLittle(output, dataBytes);
    std::vector<int16_t> pcm(dataBytes / sizeof(int16_t), marker);
    if (marker != 0) {
        for (size_t i = 0; i < pcm.size(); ++i) {
            pcm[i] = static_cast<int16_t>(marker + i % 251);
        }
    }
    if (!pcm.empty()) {
        output.write(reinterpret_cast<const char*>(pcm.data()), dataBytes);
    }
    if (!output) throw std::runtime_error("failed to create smoke-test WAV");
    return path;
}

}  // namespace audio_test
