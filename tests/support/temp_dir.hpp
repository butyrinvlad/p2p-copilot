#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <string_view>
#include <system_error>

namespace p2p::test {

// Временный каталог для тестов мигратора: создаётся в системном temp
// с уникальным именем и удаляется в деструкторе.
class TempDir {
 public:
  TempDir() {
    static std::atomic<std::uint64_t> counter{0};
    std::random_device random;

    const auto suffix = std::to_string(random()) + "-" + std::to_string(++counter);
    path_ = std::filesystem::temp_directory_path() / ("p2p-test-" + suffix);
    std::filesystem::create_directories(path_);
  }

  ~TempDir() {
    std::error_code error;
    std::filesystem::remove_all(path_, error);
  }

  TempDir(const TempDir&) = delete;
  TempDir& operator=(const TempDir&) = delete;
  TempDir(TempDir&&) = delete;
  TempDir& operator=(TempDir&&) = delete;

  [[nodiscard]] const std::filesystem::path& path() const noexcept { return path_; }

  void write(std::string_view name, std::string_view content) const {
    std::ofstream out{path_ / std::string{name}, std::ios::binary | std::ios::trunc};
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
  }

 private:
  std::filesystem::path path_;
};

}  // namespace p2p::test
