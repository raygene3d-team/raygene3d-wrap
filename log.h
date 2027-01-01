/*================================================================================
RayGene3D Framework
--------------------------------------------------------------------------------
RayGene3D is licensed under MIT License
================================================================================
The MIT License
--------------------------------------------------------------------------------
Copyright (c) 2021

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.
================================================================================*/


#pragma once

#include <cstddef>
#include <string>

namespace RayGene3D
{
  class Logger final
  {
  public:
    enum class Level { Trace, Debug, Info, Warning, Error, Critical, Off };

    struct Settings
    {
      std::string directory{"logs"};
      std::string filename{"blast3d"};
      Level console_level{Level::Debug};
      Level file_level{Level::Debug};
      bool console_enabled{true};
      bool file_enabled{true};
      bool colored{true};
      bool timestamped{true};
    };

    // Message bytes before adding metadata, excluding the terminating null.
    static constexpr std::size_t MaxMessageBytes = 1023;

    // First use creates the session. Supply custom settings before logging.
    static void Initialize() noexcept;
    static void Initialize(const Settings& settings) noexcept;
    static const std::string& GetFilePath() noexcept;
    static void SetConsoleLevel(Level level) noexcept;
    static void SetFileLevel(Level level) noexcept;
    static void Flush() noexcept;

#if defined(__clang__) || defined(__GNUC__)
    __attribute__((format(printf, 4, 5)))
#endif
    static void Write(Level level, const char* file, int line, const char* format, ...) noexcept;

    [[noreturn]] static void AssertFailed(const char* expression,
                                        const char* file, int line, const char* function);

  private:
    Logger() = delete;
    struct Impl;
    static Impl& GetInstance(const Settings* settings = nullptr);
  };
}

#define BLAST_LOG_LEVEL(level, ...) ::RayGene3D::Logger::Write(level, __FILE__, __LINE__, __VA_ARGS__)
#define BLAST_TRACE(...) BLAST_LOG_LEVEL(::RayGene3D::Logger::Level::Trace, __VA_ARGS__)
#define BLAST_DEBUG(...) BLAST_LOG_LEVEL(::RayGene3D::Logger::Level::Debug, __VA_ARGS__)
#define BLAST_INFO(...) BLAST_LOG_LEVEL(::RayGene3D::Logger::Level::Info, __VA_ARGS__)
#define BLAST_WARN(...) BLAST_LOG_LEVEL(::RayGene3D::Logger::Level::Warning, __VA_ARGS__)
#define BLAST_ERROR(...) BLAST_LOG_LEVEL(::RayGene3D::Logger::Level::Error, __VA_ARGS__)
#define BLAST_CRITICAL(...) BLAST_LOG_LEVEL(::RayGene3D::Logger::Level::Critical, __VA_ARGS__)
#define BLAST_LOG(...) BLAST_INFO(__VA_ARGS__)

// Always evaluate once, including in builds with NDEBUG.
#define BLAST_ASSERT(X) \
  do { \
    if (!(X)) [[unlikely]] \
      ::RayGene3D::Logger::AssertFailed(#X, __FILE__, __LINE__, __func__); \
  } while (false)
