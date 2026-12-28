#include "core/PageRangeParser.hpp"

#include <QStringList>
#include <algorithm>

namespace pdfstudio {

Result<QVector<PageRange>> PageRangeParser::parseRanges(const QString& expression, int totalPages) {
    if (totalPages <= 0) {
        return Result<QVector<PageRange>>::err("EMPTY_DOC", "Document has no pages.");
    }
    const QString cleaned = expression.trimmed();
    if (cleaned.isEmpty()) {
        return Result<QVector<PageRange>>::err("EMPTY_RANGE", "Enter a page range (for example: 1-3, 5, 8-10).");
    }

    QVector<PageRange> ranges;
    const QStringList parts = cleaned.split(',', Qt::SkipEmptyParts);
    for (const QString& rawPart : parts) {
        const QString part = rawPart.trimmed();
        if (part.isEmpty()) {
            continue;
        }
        const int dashIdx = part.indexOf('-');
        bool ok1 = false;
        bool ok2 = false;
        int start1 = 0;
        int end1 = 0;

        if (dashIdx < 0) {
            start1 = part.toInt(&ok1);
            end1 = start1;
            ok2 = ok1;
        } else {
            const QString left = part.left(dashIdx).trimmed();
            const QString right = part.mid(dashIdx + 1).trimmed();
            if (left.isEmpty() || right.isEmpty() || right.contains('-')) {
                return Result<QVector<PageRange>>::err(
                    "INVALID_RANGE", QString("Invalid range token: \"%1\"").arg(part));
            }
            start1 = left.toInt(&ok1);
            end1 = right.toInt(&ok2);
        }

        if (!ok1 || !ok2) {
            return Result<QVector<PageRange>>::err(
                "INVALID_NUMBER", QString("Invalid page number in: \"%1\"").arg(part));
        }
        if (start1 < 1 || end1 < 1 || start1 > totalPages || end1 > totalPages) {
            return Result<QVector<PageRange>>::err(
                "OUT_OF_RANGE",
                QString("Page range \"%1\" is outside document pages (1–%2).").arg(part).arg(totalPages));
        }
        if (end1 < start1) {
            return Result<QVector<PageRange>>::err(
                "REVERSED_RANGE", QString("End page cannot be less than start page in \"%1\".").arg(part));
        }

        ranges.append(PageRange{start1 - 1, end1 - 1});
    }

    if (ranges.isEmpty()) {
        return Result<QVector<PageRange>>::err("EMPTY_RANGE", "No valid page ranges found.");
    }
    return Result<QVector<PageRange>>::ok(std::move(ranges));
}

Result<QVector<int>> PageRangeParser::parsePageList(const QString& expression, int totalPages) {
    auto rangesRes = parseRanges(expression, totalPages);
    if (rangesRes.isErr()) {
        return Result<QVector<int>>::err(rangesRes.error());
    }
    QVector<int> pages;
    for (const PageRange& r : rangesRes.value()) {
        for (int p = r.startZeroBased; p <= r.endZeroBased; ++p) {
            pages.append(p);
        }
    }
    return Result<QVector<int>>::ok(std::move(pages));
}

QVector<PageRange> PageRangeParser::splitEveryN(int totalPages, int chunkSize) {
    QVector<PageRange> result;
    if (totalPages <= 0 || chunkSize <= 0) {
        return result;
    }
    for (int start = 0; start < totalPages; start += chunkSize) {
        const int end = std::min(totalPages - 1, start + chunkSize - 1);
        result.append(PageRange{start, end});
    }
    return result;
}

} // namespace pdfstudio
