#pragma once

#include <memory>
#include <spdlog/spdlog.h>

namespace pdfstudio {

class Logger {
public:
    static void init();
    static void shutdown();
    static std::shared_ptr<spdlog::logger> get();
};

} // namespace pdfstudio
