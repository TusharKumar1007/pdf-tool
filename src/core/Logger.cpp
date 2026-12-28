#include "core/Logger.hpp"
#include "core/AppPaths.hpp"

#include <spdlog/sinks/rotating_file_sink.h>

namespace pdfstudio {

namespace {
std::shared_ptr<spdlog::logger> g_logger;
}

void Logger::init() {
    if (g_logger) {
        return;
    }
    try {
        const auto logFile = (AppPaths::logsDir() + "/pdfstudio.log").toStdString();
        auto sink = std::make_shared<spdlog::sinks::rotating_file_sink_mt>(logFile, 5 * 1024 * 1024, 3);
        g_logger = std::make_shared<spdlog::logger>("pdfstudio", sink);
        g_logger->set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%l] [t:%t] %v");
        g_logger->set_level(spdlog::level::info);
        g_logger->flush_on(spdlog::level::warn);
        spdlog::set_default_logger(g_logger);
        g_logger->info("Logger initialized.");
    } catch (...) {
        // Never crash app startup if log file cannot be opened.
    }
}

void Logger::shutdown() {
    if (g_logger) {
        g_logger->info("Logger shutting down.");
        g_logger->flush();
        g_logger.reset();
    }
    spdlog::shutdown();
}

std::shared_ptr<spdlog::logger> Logger::get() {
    return g_logger;
}

} // namespace pdfstudio
