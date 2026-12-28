#pragma once

#include "core/Result.hpp"

#include <QVector>
#include <QString>

namespace pdfstudio {

struct PageRange {
    int startZeroBased = 0; // inclusive
    int endZeroBased = 0;   // inclusive
};

/**
 * Parses 1-based user page expressions like "1-3, 5, 8-10" into validated 0-based ranges.
 */
class PageRangeParser {
public:
    static Result<QVector<PageRange>> parseRanges(const QString& expression, int totalPages);
    static Result<QVector<int>> parsePageList(const QString& expression, int totalPages);
    static QVector<PageRange> splitEveryN(int totalPages, int chunkSize);
};

} // namespace pdfstudio
