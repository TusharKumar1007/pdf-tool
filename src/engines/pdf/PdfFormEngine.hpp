#pragma once

#include "core/Result.hpp"

#include <QImage>
#include <QRectF>
#include <QString>
#include <QStringList>
#include <QVector>

namespace pdfstudio {

enum class FormFieldType {
    Text,
    Checkbox,
    Radio,
    Choice,
    Unknown
};

struct FormFieldInfo {
    QString id;              // Unique fully-qualified field name (e.g. "Applicant.FullName")
    QString displayName;     // Tooltip (/TU) if available, otherwise leaf field name (/T)
    FormFieldType type = FormFieldType::Unknown;
    int pageIndex = 0;       // 0-based page index where widget appears
    QRectF rectPdf;          // PDF user-space rect [x0, y0, width, height] in points
    QString value;           // Text value, "Yes"/"Off" for checkbox, selected option for choice/radio
    QStringList options;     // Dropdown / list / radio export values
    bool multiline = false;
    bool readOnly = false;
};

struct SignaturePlacement {
    int pageIndex = 0;       // 0-based page index
    QRectF rectPdf;          // PDF user-space rect [x0, y0, width, height] in points
    QImage image;            // Signature image (ARGB32/transparent supported via PDF /SMask)
};

enum class PdfLinkKind {
    Uri,
    InternalPage
};

struct PdfLinkInfo {
    QString id;              // Synthetic unique ID for UI editing
    int pageIndex = 0;       // 0-based page index
    QRectF rectPdf;          // PDF user-space rect [x0, y0, width, height] in points
    PdfLinkKind kind = PdfLinkKind::Uri;
    QString uri;             // Target URL when kind == Uri
    int targetPageIndex = 0; // 0-based target page when kind == InternalPage
    QString displayText;     // Optional visible blue underlined text drawn when adding new links
};

class PdfFormEngine {
public:
    static Result<QVector<FormFieldInfo>> readFormFields(const QString& inputPath);

    static Result<void> writeFormFields(const QString& inputPath,
                                        const QString& outputPath,
                                        const QVector<FormFieldInfo>& fields,
                                        bool flatten = false,
                                        bool allowInPlace = false);

    static Result<void> embedSignatures(const QString& inputPath,
                                        const QString& outputPath,
                                        const QVector<SignaturePlacement>& signatures,
                                        bool allowInPlace = false);

    static Result<QVector<PdfLinkInfo>> readLinks(const QString& inputPath);

    static Result<void> writeLinks(const QString& inputPath,
                                   const QString& outputPath,
                                   const QVector<PdfLinkInfo>& links,
                                   bool allowInPlace = false);
};

} // namespace pdfstudio
