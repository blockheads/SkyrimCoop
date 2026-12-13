#include <join/SaveLibrary.h>
#include <string_view>
#include <utility>
#include <chrono>
#include <fstream>
#include <iostream>

namespace
{
std::optional<std::string> Read(const char* acpPath)
{
    std::ifstream file(acpPath, std::ios::binary | std::ios::ate);
    if (!file || file.tellg() < 0 || file.tellg() > SaveTransfer::kMaxSave)
        return std::nullopt;
    std::string bytes(static_cast<size_t>(file.tellg()), '\0');
    file.seekg(0);
    return file.read(bytes.data(), static_cast<std::streamsize>(bytes.size())) ? std::optional(std::move(bytes)) : std::nullopt;
}

double Since(std::chrono::steady_clock::time_point aStart)
{
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - aStart).count();
}
} // namespace

// What a guest holding OLD receives for NEW, and the time each step takes.
int main(int aCount, char* const* apArguments)
{
    const bool background = aCount == 6 && std::string_view(apArguments[5]) == "--background";
    if (aCount != 5 && !background)
    {
        std::cerr << "Usage: SaveTransferBench OLD.ess OLD.skse NEW.ess NEW.skse [--background]\n";
        return 2;
    }
    auto oldGame = Read(apArguments[1]), oldSKSE = Read(apArguments[2]);
    auto game = Read(apArguments[3]), skse = Read(apArguments[4]);
    if (!oldGame || !oldSKSE || !game || !skse)
        return 1;
    const auto purpose = background ? SaveTransfer::Purpose::Background : SaveTransfer::Purpose::Load;
    const Coop::NativeSave previous{std::move(*oldGame), std::move(*oldSKSE)};
    const Coop::NativeSave current{std::move(*game), std::move(*skse)};
    auto start = std::chrono::steady_clock::now();
    const auto cpOld = Coop::ShareWorld(previous);
    const auto cpNew = Coop::ShareWorld(current);
    if (!cpOld || !cpNew)
        return 1;
    const double cImageMs = Since(start) / 2;
    start = std::chrono::steady_clock::now();
    const auto cAlone = SaveTransfer::Encode(cpNew->Data, {}, purpose);
    const double cAloneMs = Since(start);
    start = std::chrono::steady_clock::now();
    const auto cDelta = SaveTransfer::Encode(cpNew->Data, cpOld->Data, purpose);
    const double cDeltaMs = Since(start);
    start = std::chrono::steady_clock::now();
    const auto cDecoded = SaveTransfer::Decode(cDelta, cpOld->Data, static_cast<uint32_t>(cpNew->Data.size()));
    const double cDecodeMs = Since(start);
    if (!cDecoded || SaveTransfer::Digest(*cDecoded) != cpNew->Id || SaveTransfer::Decode(cAlone, {}, static_cast<uint32_t>(cpNew->Data.size())) != cpNew->Data)
        return 1;
    std::cout << "mode=" << (background ? "background" : "load")
              << " files=" << current.game.size() + current.coSave.size() << " image=" << cpNew->Data.size()
              << " alone=" << cAlone.size()
              << " against_old=" << cDelta.size() << " image_ms=" << cImageMs << " alone_ms=" << cAloneMs
              << " against_old_ms=" << cDeltaMs << " decode_ms=" << cDecodeMs << "\n";
}
