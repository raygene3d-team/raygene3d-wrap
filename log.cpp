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
#include <cstdarg>
#include <ctime>
#include <filesystem>
#include <stdexcept>
#include <string_view>
#include <cerrno>
#include <cstdio>
#include <system_error>
#include <spdlog/details/os.h>
#include <spdlog/logger.h>
#include <spdlog/sinks/basic_file_sink.h>
#include <spdlog/sinks/dist_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>

namespace RayGene3D
{
  namespace
  {
    std::string CreateLogFile(const Logger::Settings& settings)
    {
      if (!settings.directory.empty()) std::filesystem::create_directories(settings.directory);
      const auto prefix = (std::filesystem::path(settings.directory) / settings.filename).generic_string();
      if (!settings.timestamped) return prefix + ".log";
      const auto now = std::time(nullptr);
      const auto local = spdlog::details::os::localtime(now);
      char stamp[32];
      std::strftime(stamp, sizeof(stamp), "%Y-%m-%d_%H-%M-%S", &local);
      const std::string base = prefix + "_" + stamp;
      // Reserve the name exclusively, even for simultaneous launches.
      for (unsigned i = 0; ; ++i)
      {
        const auto path = base + (i ? "_" + std::to_string(i) : "") + ".log";
        if (auto file = std::fopen(path.c_str(), "wx"))
        {
          std::fclose(file);
          return path;
        }
        if (errno != EEXIST) throw std::system_error(errno, std::generic_category(), path);
      }
    }

    spdlog::level::level_enum Severity(Logger::Level level)
    {
      static constexpr spdlog::level::level_enum levels[] = {
        spdlog::level::trace, spdlog::level::debug, spdlog::level::info, spdlog::level::warn,
        spdlog::level::err, spdlog::level::critical, spdlog::level::off
      };
      return levels[static_cast<size_t>(level)];
    }
  }

  struct Logger::Impl
  {
    std::string path;
    spdlog::logger logger{""};
    spdlog::sink_ptr console;
    spdlog::sink_ptr file;

    explicit Impl(const Settings& settings)
    {
      // Serialize delivery to both sinks so concurrent records stay in the same order.
      auto outputs = std::make_shared<spdlog::sinks::dist_sink_mt>();
      if (settings.console_enabled)
      {
        const auto color = settings.colored ? spdlog::color_mode::automatic : spdlog::color_mode::never;
        console = std::make_shared<spdlog::sinks::stdout_color_sink_st>(color);
        // Match spdlog's default display while keeping source locations in the file only.
        console->set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%^%l%$] %v");
        console->set_level(Severity(settings.console_level));
        outputs->add_sink(console);
      }
      if (settings.file_enabled)
      {
        try
        {
          path = CreateLogFile(settings);
          file = std::make_shared<spdlog::sinks::basic_file_sink_st>(path, !settings.timestamped);
          file->set_level(Severity(settings.file_level));
          outputs->add_sink(file);
        }
        catch (const std::exception& error)
        {
          path.clear();
          std::fprintf(stderr, "File logging disabled: %s\n", error.what());
        }
      }
      logger.sinks().push_back(outputs);
      logger.set_level(spdlog::level::trace);
      logger.flush_on(spdlog::level::trace);
    }
  };

  Logger::Logger(const Settings& settings) : impl(std::make_unique<Impl>(settings)) {}
  Logger::~Logger() = default;

  Logger& Logger::GetInstance(const Settings* settings)
  {
    static Logger instance(settings ? *settings : Settings{});
    return instance;
  }

  void Logger::Initialize()
  {
    GetInstance();
  }

  void Logger::Initialize(const Settings& settings)
  {
    GetInstance(&settings);
  }

  const std::string& Logger::GetFilePath()
  {
    return GetInstance().impl->path;
  }

  void Logger::SetConsoleLevel(Level level)
  {
    const auto& sink = GetInstance().impl->console;
    if (sink) sink->set_level(Severity(level));
  }

  void Logger::SetFileLevel(Level level)
  {
    const auto& sink = GetInstance().impl->file;
    if (sink) sink->set_level(Severity(level));
  }

  void Logger::Flush()
  {
    GetInstance().impl->logger.flush();
  }

  void Logger::AssertFailed(const char* expression,
                           const char* file, int line, const char* function)
  {
    // The exception handler owns reporting, so each failure is logged once.
    const std::string_view path(file);
    const auto name = path.substr(path.find_last_of("/\\") + 1);
    throw std::runtime_error(std::string("Assertion failed: ") + expression + " at " +
      std::string(name) + ":" + std::to_string(line) + " in " + function);
  }

  void Logger::Write(Level level, const char* file, int line, const char* format, ...)
  {
    const auto severity = Severity(level);
    const spdlog::source_loc source{file, line, ""};
    auto& logger = GetInstance().impl->logger;
    // Preserve printf syntax for existing callers, including multiline shader diagnostics.
    char buffer[1024];
    va_list args;
    va_start(args, format);
    const int length = std::vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);

    if (length < 0)
      logger.log(source, spdlog::level::err, "Failed to format log message");
    else if (static_cast<size_t>(length) < sizeof(buffer))
      logger.log(source, severity, "{}", buffer);
    else
    {
      std::string message(length, '\0');
      va_start(args, format);
      std::vsnprintf(message.data(), message.size() + 1, format, args);
      va_end(args);
      logger.log(source, severity, "{}", message);
    }
  }
}
