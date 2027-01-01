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


#include "log.h"
#include "handle.h"
#include <cerrno>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <mutex>
#include <stdexcept>
#include <string_view>
#include <system_error>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace RayGene3D
{
  namespace
  {
    using FileHandle = UniqueHandle<std::FILE*, std::fclose>;

    std::tm LocalTime(std::time_t time) noexcept
    {
      std::tm local{};
#ifdef _WIN32
      localtime_s(&local, &time);
#else
      localtime_r(&time, &local);
#endif
      return local;
    }

    FileHandle OpenLogFile(const Logger::Settings& settings, std::string& path)
    {
      if (!settings.directory.empty()) std::filesystem::create_directories(settings.directory);
      auto base = (std::filesystem::path(settings.directory) / settings.filename).generic_string();
      if (settings.timestamped)
      {
        const auto local = LocalTime(std::time(nullptr));
        char stamp[32]{};
        std::strftime(stamp, sizeof(stamp), "_%Y-%m-%d_%H-%M-%S", &local);
        base += stamp;
      }

      // Keep the exclusively created file open even when processes start simultaneously.
      for (unsigned i = 0; ; ++i)
      {
        path = base + (i ? "_" + std::to_string(i) : "") + ".log";
        FileHandle file(std::fopen(path.c_str(), settings.timestamped ? "wx" : "w"));
        if (file) return file;
        if (!settings.timestamped || errno != EEXIST)
          throw std::system_error(errno, std::generic_category(), path);
      }
    }

    const char* LevelName(Logger::Level level) noexcept
    {
      switch (level)
      {
      case Logger::Level::Trace: return "trace";
      case Logger::Level::Debug: return "debug";
      case Logger::Level::Info: return "info";
      case Logger::Level::Warning: return "warning";
      case Logger::Level::Error: return "error";
      case Logger::Level::Critical: return "critical";
      default: return "off";
      }
    }

    void WriteConsoleLevel(Logger::Level level, bool colored)
    {
      const char* name = LevelName(level);
#ifdef _WIN32
      const auto output = GetStdHandle(STD_OUTPUT_HANDLE);
      CONSOLE_SCREEN_BUFFER_INFO info{};
      if (colored && GetConsoleScreenBufferInfo(output, &info))
      {
        constexpr WORD colors[] = { 7, 3, 2, 14, 12, 79 };
        std::fflush(stdout);
        if (SetConsoleTextAttribute(output, colors[static_cast<size_t>(level)]))
        {
          std::fputs(name, stdout);
          std::fflush(stdout);
          SetConsoleTextAttribute(output, info.wAttributes);
          return;
        }
      }
#else
      if (colored)
      {
        constexpr const char* colors[] = { "37", "36", "32", "1;33", "1;31", "1;37;41" };
        std::fprintf(stdout, "\033[%sm%s\033[0m", colors[static_cast<size_t>(level)], name);
        return;
      }
#endif
      std::fputs(name, stdout);
    }

    void WriteBody(std::FILE* output, std::string_view message)
    {
      std::fwrite(message.data(), 1, message.size(), output);
      std::fputc('\n', output);
      std::fflush(output);
    }
  }

  struct Logger::Impl
  {
    std::mutex mutex;
    std::string path;
    FileHandle file;
    Level console_level;
    Level file_level;
    const bool console_enabled;
    bool colored;

    explicit Impl(const Settings& settings)
      : console_level(settings.console_level)
      , file_level(settings.file_level)
      , console_enabled(settings.console_enabled)
      , colored(settings.colored)
    {
#ifndef _WIN32
      const auto* term = std::getenv("TERM");
      colored = colored && isatty(fileno(stdout)) && term && std::strcmp(term, "dumb") != 0;
#endif
      if (settings.file_enabled)
      {
        try
        {
          file = OpenLogFile(settings, path);
        }
        catch (const std::exception& error)
        {
          path.clear();
          std::fprintf(stderr, "File logging disabled: %s\n", error.what());
        }
      }
    }

    void Write(Level level, const char* source, int line, std::string_view message)
    {
      // One lock keeps both outputs in the same order, including concurrent level changes.
      std::lock_guard lock(mutex);
      const bool console = console_enabled && level >= console_level;
      const bool persist = file && level >= file_level;
      if (!console && !persist) return;

      using namespace std::chrono;
      const auto now = system_clock::now();
      const auto second = floor<seconds>(now);
      const auto millis = static_cast<int>(duration_cast<milliseconds>(now - second).count());
      const auto local = LocalTime(system_clock::to_time_t(second));
      char stamp[32]{};
      std::strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", &local);

      if (console)
      {
        std::fprintf(stdout, "[%s.%03d] [", stamp, millis);
        WriteConsoleLevel(level, colored);
        std::fputs("] ", stdout);
        WriteBody(stdout, message);
      }
      if (persist)
      {
        auto* output = file.get();
        std::fprintf(output, "[%s.%03d] [%s] ", stamp, millis, LevelName(level));
        if (source && line > 0)
        {
          const std::string_view full(source);
          const auto name = full.substr(full.find_last_of("/\\") + 1);
          std::fprintf(output, "[%s:%d] ", name.data(), line);
        }
        WriteBody(output, message);
        if (std::ferror(output))
        {
          file.reset();
          std::fputs("File logging disabled after write failure\n", stderr);
        }
      }
    }
  };

  Logger::Impl& Logger::GetInstance(const Settings* settings)
  {
    static Impl instance(settings ? *settings : Settings{});
    return instance;
  }

  // Logging is best effort, including during exception unwinding.
  void Logger::Initialize() noexcept try
  {
    GetInstance();
  }
  catch (...) {}

  void Logger::Initialize(const Settings& settings) noexcept try
  {
    GetInstance(&settings);
  }
  catch (...) {}

  const std::string& Logger::GetFilePath() noexcept try
  {
    auto& state = GetInstance();
    std::lock_guard lock(state.mutex);
    // Keep path immutable because earlier callers can retain a reference.
    if (state.file) return state.path;
    static const std::string disabled;
    return disabled;
  }
  catch (...)
  {
    static const std::string empty;
    return empty;
  }

  void Logger::SetConsoleLevel(Level level) noexcept try
  {
    auto& state = GetInstance();
    std::lock_guard lock(state.mutex);
    state.console_level = level;
  }
  catch (...) {}

  void Logger::SetFileLevel(Level level) noexcept try
  {
    auto& state = GetInstance();
    std::lock_guard lock(state.mutex);
    state.file_level = level;
  }
  catch (...) {}

  void Logger::Flush() noexcept try
  {
    auto& state = GetInstance();
    std::lock_guard lock(state.mutex);
    if (state.console_enabled) std::fflush(stdout);
    if (state.file) std::fflush(state.file.get());
  }
  catch (...) {}

  void Logger::AssertFailed(const char* expression,
                           const char* file, int line, const char* function)
  {
    // The exception handler owns reporting, so each failure is logged once.
    const std::string_view path(file);
    const auto name = path.substr(path.find_last_of("/\\") + 1);
    throw std::runtime_error(std::string("Assertion failed: ") + expression + " at " +
      std::string(name) + ":" + std::to_string(line) + " in " + function);
  }

  void Logger::Write(Level level, const char* file, int line, const char* format, ...) noexcept try
  {
    if (level < Level::Trace || level >= Level::Off || !format) return;
    char buffer[MaxMessageBytes + 1];
    va_list args;
    va_start(args, format);
    const int length = std::vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);

    if (length < 0)
    {
      GetInstance().Write(Level::Error, file, line, "Failed to format log message");
      return;
    }

    auto size = static_cast<size_t>(length);
    if (size > MaxMessageBytes)
    {
      constexpr std::string_view suffix = " [truncated]";
      static_assert(suffix.size() < MaxMessageBytes);
      size = MaxMessageBytes - suffix.size();
      // If the first omitted byte continues a UTF-8 sequence, omit the entire character.
      while (size && (static_cast<unsigned char>(buffer[size]) & 0xc0) == 0x80) --size;
      std::memcpy(buffer + size, suffix.data(), suffix.size());
      size += suffix.size();
    }
    GetInstance().Write(level, file, line, {buffer, size});
  }
  catch (...) {}
}
