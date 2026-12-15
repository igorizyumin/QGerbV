// Qt6 frontend for gerbv
// This program is free software; you can redistribute it and/or
// modify it under the terms of the GNU General Public License
// as published by the Free Software Foundation; either version 2
// of the License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program; if not, see
// <https://www.gnu.org/licenses/>.

/** \file main.cpp
    \brief Entry point of the Qt frontend.

    Mirrors the old main.c: opens files given on the command line (using the
    CLI default layer palette), supports headless export via -x/-o with the
    old render-info math (dpi/window/origin/border), and otherwise starts the
    GUI. */

#include "Export.h"
#include <cstdint>
#include "LogHub.h"
#include "MainWindow.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QSettings>
#include <QStringList>
#include <QTimer>

#include "ProjectFile.h"

#include <gerbv.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <print>

#include <filesystem>

namespace {

/// One entry of the command line layer color palette (old main.c
/// mainDefaultColors).
struct LayerColor {
    unsigned char red;
    unsigned char green;
    unsigned char blue;
    unsigned char alpha;
};

const LayerColor kDefaultColors[] = {
    {115, 115, 222, 177}, {255, 127, 115, 177}, {193, 0, 224, 177},
    {117, 242, 103, 177}, {0, 195, 195, 177},   {213, 253, 51, 177},
    {209, 27, 104, 177},  {255, 197, 51, 177},  {186, 186, 186, 177},
    {211, 211, 255, 177}, {253, 210, 206, 177}, {236, 194, 242, 177},
    {208, 249, 204, 177}, {183, 255, 255, 177}, {241, 255, 183, 177},
    {255, 202, 225, 177}, {253, 238, 197, 177}, {226, 226, 226, 177},
};
constexpr int kNumDefaultColors = int(sizeof(kDefaultColors) / sizeof(LayerColor));

/// Parse "#RRGGBB" or "#RRGGBBAA" into 0-255 components, like the old CLI.
bool parseHexColor(const QString &arg, int *r, int *g, int *b, int *a,
                   bool withAlpha, QString *error)
{
    const QString text = arg.trimmed();
    auto component = [&text](int index, int *value) -> bool {
        if (index + 2 > text.size()) {
            return false;
        }
        bool ok = false;
        const int parsed = text.mid(index, 2).toInt(&ok, 16);
        if (!ok || parsed < 0 || parsed > 255) {
            *value = -1;
            return false;
        }
        *value = parsed;
        return true;
    };

    *r = *g = *b = -1;
    *a = withAlpha ? -1 : 177;
    if ((text.size() != 7 && text.size() != 9) || !text.startsWith('#')
        || !component(1, r) || !component(3, g) || !component(5, b)
        || (withAlpha && !component(7, a))) {
        *error = QObject::tr("Specified color format is not recognized "
                             "(use #RRGGBB or #RRGGBBAA).");
        return false;
    }
    return true;
}

/// "WxH" or "W;H" pair parser (dpi, origin, window, geometry).
bool parsePair(const QString &arg, double *first, double *second)
{
    const QString text = arg.trimmed();
    const int separator = text.indexOf(QLatin1Char('x'));
    const int altSeparator = text.indexOf(QLatin1Char(';'));
    const int index = separator >= 0 ? separator : altSeparator;
    if (index <= 0) {
        return false;
    }
    bool okFirst = false;
    bool okSecond = false;
    *first = text.left(index).toDouble(&okFirst);
    *second = text.mid(index + 1).toDouble(&okSecond);
    return okFirst && okSecond;
}



/// Extra log sink for --log, mirroring the old -l handling.
std::ofstream g_logFile;
bool g_quiet = false;

void fileLogHandler(void * /*userData*/, int level, const char *message)
{
    if (!g_logFile.is_open()) {
        return;
    }
    if (g_quiet && !(level & (GERBV_LOG_ERROR | GERBV_LOG_CRITICAL
                              | GERBV_LOG_WARNING))) {
        return;
    }
    const char *prefix = "note: ";
    if (level & GERBV_LOG_ERROR) {
        prefix = "error: ";
    } else if (level & GERBV_LOG_CRITICAL) {
        prefix = "fatal: ";
    } else if (level & GERBV_LOG_WARNING) {
        prefix = "warning: ";
    } else if (level & GERBV_LOG_MESSAGE) {
        prefix = "info: ";
    } else if (level & GERBV_LOG_INFO) {
        prefix = "info: ";
    }
    std::println(g_logFile, "{}{}", prefix, message ? message : "");
    g_logFile.flush();
}

/// GUI-mode sink for --log: writes the file and forwards to LogHub's
/// bridge. gerbv_log_set_handler() is a single-slot sink, so the file
/// handler must chain into LogHub instead of replacing it (otherwise the
/// Messages pane stays empty and the startup buffer is never replayed).
void chainedLogHandler(void *userData, int level, const char *message)
{
    fileLogHandler(userData, level, message);
    LogHub::logBridge(userData, level, message);
}

} // namespace

int main(int argc, char *argv[])
{
    // Export mode never shows a window, but QApplication still requires a
    // platform plugin, and on a headless machine the default xcb plugin
    // aborts the process before argument parsing even runs. Select the
    // offscreen plugin for export invocations unless the caller already
    // chose a platform explicitly.
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) {
        for (int i = 1; i < argc; ++i) {
            const QString arg = QString::fromLocal8Bit(argv[i]);
            if (arg == "-x" || arg == "--export" || arg.startsWith("--export=")
                || (arg.startsWith("-x") && arg.size() > 2)) {
                qputenv("QT_QPA_PLATFORM", "offscreen");
                break;
            }
        }
    }

    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("QGerbV"));
    app.setApplicationDisplayName(QStringLiteral("QGerbV"));
    // Keep the pre-rename "gerbv" identity for QSettings (constructed with
    // explicit org/app at every settings site) so user settings survive the
    // rename to QGerbV.
    app.setOrganizationName(QStringLiteral("gerbv"));
    app.setApplicationVersion(QString::fromUtf8(GERBV_VERSION_STRING));

    QString exportTypeNames;
    for (int i = 0; i < gerbvExport::kTypeCount; ++i) {
        if (i > 0) {
            exportTypeNames += QLatin1Char(' ');
        }
        exportTypeNames += QString::fromLatin1(
            gerbvExport::typeName(static_cast<gerbvExport::Type>(i)));
    }

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("gerber file viewer"));
    parser.addHelpOption();
    parser.addVersionOption();

    QCommandLineOption exportOption(
        {QStringLiteral("x"), QStringLiteral("export")},
        QObject::tr("Export instead of showing the GUI. Type: %1.")
            .arg(exportTypeNames),
        QStringLiteral("type"));
    QCommandLineOption outputOption(
        {QStringLiteral("o"), QStringLiteral("output")},
        QObject::tr("Output file of the export (default: output.<type>)"),
        QStringLiteral("file"));
    QCommandLineOption antialiasOption(
        {QStringLiteral("a"), QStringLiteral("antialias")},
        QObject::tr("Use antialiasing for generated bitmap output"));
    QCommandLineOption svgLayersOption(
        QStringLiteral("svg-layers"),
        QObject::tr("Export SVG with layers as Inkscape layers"));
    QCommandLineOption svgCairoOption(
        QStringLiteral("svg-cairo"),
        QObject::tr("Use Cairo's SVG surface instead of the optimized writer"));
    QCommandLineOption backgroundOption(
        {QStringLiteral("b"), QStringLiteral("background")},
        QObject::tr("Set the background color, hex format #RRGGBB"),
        QStringLiteral("color"));
    QCommandLineOption foregroundOption(
        {QStringLiteral("f"), QStringLiteral("foreground")},
        QObject::tr("Set layer colors (repeatable), hex format #RRGGBB or "
                    "#RRGGBBAA"),
        QStringLiteral("color"));
    QCommandLineOption borderOption(
        {QStringLiteral("B"), QStringLiteral("border")},
        QObject::tr("Border around the image in percent of the width/height"),
        QStringLiteral("percent"));
    QCommandLineOption dpiOption(
        {QStringLiteral("D"), QStringLiteral("dpi")},
        QObject::tr("Resolution (dots per inch) for the output, <R> or <XxY>"),
        QStringLiteral("dpi"));
    QCommandLineOption originOption(
        {QStringLiteral("O"), QStringLiteral("origin")},
        QObject::tr("Use the specified coordinates (in inches) for the lower "
                    "left corner, <XxY> or <X;Y>"),
        QStringLiteral("coords"));
    QCommandLineOption windowInchOption(
        {QStringLiteral("W"), QStringLiteral("window_inch")},
        QObject::tr("Output size in inches, <WxH>"),
        QStringLiteral("size"));
    QCommandLineOption windowOption(
        {QStringLiteral("w"), QStringLiteral("window")},
        QObject::tr("Output size in pixels, <WxH>"),
        QStringLiteral("size"));
    QCommandLineOption rotateOption(
        {QStringLiteral("r"), QStringLiteral("rotate")},
        QObject::tr("Rotate layers by the given degrees"),
        QStringLiteral("degrees"));
    QCommandLineOption mirrorOption(
        {QStringLiteral("m"), QStringLiteral("mirror")},
        QObject::tr("Mirror layers around axis x or y"),
        QStringLiteral("axis"));
    QCommandLineOption projectOption(
        {QStringLiteral("p"), QStringLiteral("project")},
        QObject::tr("Load the given QGerbV project file"),
        QStringLiteral("file"));
    QCommandLineOption toolsOption(
        {QStringLiteral("t"), QStringLiteral("tools")},
        QObject::tr("Load tool diameter file"),
        QStringLiteral("file"));
    QCommandLineOption logOption(
        {QStringLiteral("l"), QStringLiteral("log")},
        QObject::tr("Write log messages to the given file"),
        QStringLiteral("file"));
    QCommandLineOption quietOption(
        {QStringLiteral("q"), QStringLiteral("quiet")},
        QObject::tr("Quiet mode, suppress non-warning log output"));
    QCommandLineOption geometryOption(
        QStringLiteral("geometry"),
        QObject::tr("Initial GUI window size, <WxH>"),
        QStringLiteral("size"));
    QCommandLineOption unitsOption(
        {QStringLiteral("u"), QStringLiteral("units")},
        QObject::tr("Default display unit: inch, mm or mil"),
        QStringLiteral("unit"));

    for (const QCommandLineOption &option :
         {exportOption, outputOption, antialiasOption, svgLayersOption,
          svgCairoOption, backgroundOption, foregroundOption, borderOption,
          dpiOption, originOption, windowInchOption, windowOption,
          rotateOption, mirrorOption, projectOption, toolsOption, logOption,
          quietOption, geometryOption, unitsOption}) {
        parser.addOption(option);
    }
    parser.addPositionalArgument(QStringLiteral("file"),
                                 QStringLiteral("Gerber files to open"),
                                 QStringLiteral("[file...]"));
    parser.process(app);

    if (!parser.isSet(exportOption)) {
        // Capture parse warnings emitted before the GUI exists.
        LogHub::instance().install();
    }

    // Layer palette: CLI defaults, overridden by -f like the old main.c.
    LayerColor palette[kNumDefaultColors];
    std::copy(std::begin(kDefaultColors), std::end(kDefaultColors),
              std::begin(palette));
    int layerColorIndex = 0;
    QString error;
    for (const QString &color : parser.values(foregroundOption)) {
        int r, g, b, a;
        const bool withAlpha = color.trimmed().size() == 9;
        if (!parseHexColor(color, &r, &g, &b, &a, withAlpha, &error)) {
            std::println(std::cerr, "{}", qUtf8Printable(error));
            return 1;
        }
        palette[layerColorIndex] = LayerColor {
            static_cast<unsigned char>(r), static_cast<unsigned char>(g),
            static_cast<unsigned char>(b), static_cast<unsigned char>(a)};
        ++layerColorIndex;
        if (layerColorIndex >= kNumDefaultColors) {
            layerColorIndex = 0;
        }
    }

    if (parser.isSet(logOption)) {
        g_logFile.open(parser.value(logOption).toUtf8().constData(),
                       std::ios::out | std::ios::trunc);
        if (!g_logFile.is_open()) {
            std::println(std::cerr, "Cannot open log file \"{}\"",
                         qUtf8Printable(parser.value(logOption)));
            return 1;
        }
        if (parser.isSet(exportOption)) {
            // Export mode has no LogHub sink; the file is the only handler.
            gerbv_log_set_handler(&fileLogHandler, nullptr);
        } else {
            // GUI mode: chain the file sink into LogHub's bridge (installed
            // above) instead of replacing it.
            gerbv_log_set_handler(&chainedLogHandler, nullptr);
        }
    }
    g_quiet = parser.isSet(quietOption);

    if (parser.isSet(unitsOption)) {
        const QString unit = parser.value(unitsOption);
        int index = 0;
        if (unit == QLatin1String("mm")) {
            index = 1;
        } else if (unit == QLatin1String("inch") || unit == QLatin1String("in")) {
            index = 2;
        }
        // Pre-rename identity: settings must survive the QGerbV rename.
        QSettings(QStringLiteral("gerbv"), QStringLiteral("gerbv"))
            .setValue(QStringLiteral("visual/unit"), index);
    }

    std::unique_ptr<gerbv_project_t> project = gerbv_create_project();
    // Executable-relative paths, like the old main.c.
    project->execname = argv[0];
    project->execpath = std::filesystem::path(argv[0]).parent_path().string();

    if (parser.isSet(backgroundOption)) {
        int r, g, b, a;
        if (!parseHexColor(parser.value(backgroundOption), &r, &g, &b, &a,
                           false, &error)) {
            std::println(std::cerr, "{}", qUtf8Printable(error));
            return 1;
        }
        project->background = gerbv_color_t {static_cast<uint16_t>(r * 257),
                                             static_cast<uint16_t>(g * 257),
                                             static_cast<uint16_t>(b * 257)};
    }

    if (parser.isSet(svgCairoOption)) {
        project->use_cairo_svg = true;
    }

    if (parser.isSet(toolsOption)) {
        std::optional<ToolTable> toolTable = gerbv_process_tools_file(
                parser.value(toolsOption).toUtf8().constData());
        if (toolTable) {
            project->tool_table = std::move(*toolTable);
        } else {
            /* A broken or missing tool file is not fatal: keep going without
               it (drill files fall back to synthetic tool sizes). */
            std::println(std::cerr, "Cannot load tool file \"{}\"; "
                         "continuing without it",
                         qUtf8Printable(parser.value(toolsOption)));
        }
    }

    // Open command line files, cycling the palette exactly like the old
    // main.c did (and remembering the last directory for file dialogs).
    int loadedIndex = 0;
    bool missingInput = false;
    for (const QString &argument : parser.positionalArguments()) {
        const QByteArray path = argument.toUtf8();
        if (!std::filesystem::exists(path.constData())) {
            /* A missing input file used to export silently with status 0;
               headless callers need the failure in the exit status.  (A
               file that exists but fails to parse keeps the historic
               warn-and-continue behavior -- only missing files are fatal
               here.) */
            missingInput = true;
        }
        const LayerColor &color = palette[loadedIndex % kNumDefaultColors];
        project->open_layer_from_filename_with_color(path.constData(), color.red * 257, color.green * 257,
            color.blue * 257, color.alpha * 257);
        project->path = std::filesystem::path(path.constData()).parent_path().string();
        ++loadedIndex;
    }

    if (parser.isSet(projectOption)) {
        QString projectError;
        if (!projectfile::open(*project, parser.value(projectOption),
                               &projectError)) {
            std::println(std::cerr, "{}", qUtf8Printable(projectError));
            return 1;
        }
    }

    // Initial rotation / mirroring applied to all loaded layers, like the
    // old -r / -m handling.
    if (parser.isSet(rotateOption) || parser.isSet(mirrorOption)) {
        const double rotation = parser.isSet(rotateOption)
                                    ? parser.value(rotateOption).toDouble()
                                          * std::numbers::pi / 180.0
                                    : 0.0;
        const bool mirrorX = parser.isSet(mirrorOption)
                             && parser.value(mirrorOption) == QLatin1String("x");
        const bool mirrorY = parser.isSet(mirrorOption)
                             && parser.value(mirrorOption) == QLatin1String("y");
        for (int i = 0; i <= project->last_loaded; ++i) {
            if (!project->file[i]) {
                continue;
            }
            project->file[i]->transform.rotation += rotation;
            project->file[i]->transform.mirrorAroundX = mirrorX;
            project->file[i]->transform.mirrorAroundY = mirrorY;
        }
    }

    if (parser.isSet(exportOption)) {
        if (missingInput) {
            std::println(std::cerr,
                         "Error: input file does not exist; aborting "
                         "export.");
            return 1;
        }
        const QString typeName = parser.value(exportOption);
        int exportType = -1;
        for (int i = 0; i < gerbvExport::kTypeCount; ++i) {
            if (typeName == QString::fromLatin1(
                                gerbvExport::typeName(
                                    static_cast<gerbvExport::Type>(i)))) {
                exportType = i;
                break;
            }
        }
        if (exportType < 0) {
            std::println(std::cerr, "Unrecognized \"{}\" export type.",
                         qUtf8Printable(typeName));
            return 1;
        }

        // Render-info math ported from the old main.c -x handling. The old
        // code kept these values in gfloat; mirror that exactly so exports
        // stay bit-identical to the golden images.
        gerbvExport::Options options;
        options.antialias = parser.isSet(antialiasOption);
        options.svgLayers = parser.isSet(svgLayersOption);

        gerbv_render_size_t boundingBox;
        project->get_boundingbox(&boundingBox);

        float originX = static_cast<float>(boundingBox.left);
        float originY = static_cast<float>(boundingBox.top);
        float dpiX = 72.0f;
        float dpiY = 72.0f;
        float width = 0.0f;
        float height = 0.0f;
        bool userSuppliedWindow = false;
        bool windowInPixels = false;
        if (parser.isSet(windowOption)) {
            double parsedW = 0;
            double parsedH = 0;
            if (!parsePair(parser.value(windowOption), &parsedW, &parsedH)) {
                std::println(std::cerr, "Bad window \"{}\"",
                             qUtf8Printable(parser.value(windowOption)));
                return 1;
            }
            width = static_cast<float>(parsedW);
            height = static_cast<float>(parsedH);
            userSuppliedWindow = true;
            windowInPixels = true;
        } else if (parser.isSet(windowInchOption)) {
            double parsedW = 0;
            double parsedH = 0;
            if (!parsePair(parser.value(windowInchOption), &parsedW, &parsedH)) {
                std::println(std::cerr, "Bad window \"{}\"",
                             qUtf8Printable(parser.value(windowInchOption)));
                return 1;
            }
            width = static_cast<float>(parsedW);
            height = static_cast<float>(parsedH);
            userSuppliedWindow = true;
        }
        if (parser.isSet(dpiOption)) {
            double first = 0;
            double second = 0;
            if (parsePair(parser.value(dpiOption), &first, &second)) {
                dpiX = static_cast<float>(first);
                dpiY = static_cast<float>(second);
            } else {
                dpiX = dpiY = static_cast<float>(parser.value(dpiOption).toDouble());
            }
        }
        if (parser.isSet(originOption)) {
            double first = 0;
            double second = 0;
            if (parsePair(parser.value(originOption), &first, &second)) {
                originX = static_cast<float>(first);
                originY = static_cast<float>(second);
            }
        }

        float boardWidth =
            static_cast<float>(boundingBox.right) - originX + 0.001f;
        float boardHeight =
            static_cast<float>(boundingBox.bottom) - originY + 0.001f;
        if (!userSuppliedWindow) {
            width = boardWidth;
            height = boardHeight;
        } else {
            const bool userSuppliedDpi =
                parser.isSet(dpiOption);
            if (!userSuppliedDpi && windowInPixels) {
                dpiX = std::min((width - 0.5f) / boardWidth,
                                (height - 0.5f) / boardHeight);
                dpiY = dpiX;
                originX -= 0.5f / dpiX;
                originY -= 0.5f / dpiY;
            }
        }

        float border = GERBV_DEFAULT_BORDER_COEFF;
        if (parser.isSet(borderOption)) {
            border = static_cast<float>(parser.value(borderOption).toDouble());
        }
        if (border != 0.0f) {
            if (!windowInPixels) {
                originX -= (width * border) / 2.0f;
                originY -= (height * border) / 2.0f;
                width += width * border;
                height += height * border;
            } else {
                originX -= ((width / dpiX) * border) / 2.0f;
                originY -= ((height / dpiX) * border) / 2.0f;
                dpiX -= dpiX * border;
                dpiY -= dpiY * border;
            }
        }

        if (!windowInPixels) {
            width *= dpiX;
            height *= dpiY;
        }
        if (width <= 0.0f) {
            width = 1.0f;
        }
        if (height <= 0.0f) {
            height = 1.0f;
        }

        options.dpi = dpiX;
        options.renderWidth = static_cast<int>(width);
        options.renderHeight = static_cast<int>(height);
        options.originX = originX;
        options.originY = originY;

        const QString filename =
            parser.isSet(outputOption)
                ? parser.value(outputOption)
                : gerbvExport::defaultFileName(
                      static_cast<gerbvExport::Type>(exportType));
        const int status = gerbvExport::exportProject(
            project.get(), static_cast<gerbvExport::Type>(exportType), filename,
            options);
        if (g_logFile.is_open()) {
            g_logFile.close();
        }
        return status;
    }

    QSize initialSize;
    if (parser.isSet(geometryOption)) {
        double w = 0;
        double h = 0;
        if (parsePair(parser.value(geometryOption), &w, &h)) {
            initialSize = QSize(static_cast<int>(w), static_cast<int>(h));
        }
    }

    MainWindow window(*project, nullptr, initialSize,
                      parser.isSet(projectOption));
    window.show();

    // Dev hook: GERBV_SCREENSHOT=<file> grabs the window once (works with
    // QT_QPA_PLATFORM=offscreen) and quits — used for headless UI checks.
    if (qEnvironmentVariableIsSet("GERBV_SCREENSHOT")) {
        QTimer::singleShot(800, [&window] {
            window.grab().save(qEnvironmentVariable("GERBV_SCREENSHOT"));
            QApplication::quit();
        });
    }

    const int status = app.exec();
    if (g_logFile.is_open()) {
        g_logFile.close();
    }
    return status;
}