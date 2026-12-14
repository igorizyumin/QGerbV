/*
 * Qt6 frontend for gerbv
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, see
 * <https://www.gnu.org/licenses/>.
 */

/** \file ProjectFile.cpp
    \brief Implementation of the JSON project file format.

    Replaces the former TinyScheme-based format. The document layout:

    \code
    {
      "format": "gerbv-project",
      "version": 1,
      "renderType": 0,
      "background": {"red": 0, "green": 0, "blue": 0},
      "layers": [
        {
          "file": "top.gbr",
          "color": {"red": 65535, "green": 0, "blue": 0},
          "alpha": 45489,
          "inverted": false,
          "visible": true,
          "translate": [0.0, 0.0],
          "rotation": 0.0,
          "scale": [1.0, 1.0],
          "mirror": [false, false],
          "attributes": [{"name": "units", "type": "Enum", "value": 1}]
        }
      ]
    }
    \endcode

    Colors are 16-bit-per-component like gerbv_color_t; alpha is the
    16-bit layer alpha. Layer file names are stored relative to the project
    file when they share its directory. */

#include "ProjectFile.h"
#include <cstdint>

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>

#include <algorithm>
#include <vector>

namespace {

//! Schema version of the JSON project format written by this build.
constexpr int kFormatVersion = 1;
const char kFormatKey[] = "gerbv-project";

//! Layer alpha used when the document omits it (177/255 in 16-bit).
constexpr int kDefaultAlpha = 177 * 257;

QJsonObject colorToJson(gerbv_color_t color)
{
    return {{"red", int(color.red)},
            {"green", int(color.green)},
            {"blue", int(color.blue)}};
}

bool colorFromJson(const QJsonValue &value, gerbv_color_t *color,
                   QString *error)
{
    const QJsonObject object = value.toObject();
    if (object.isEmpty()) {
        *error = QStringLiteral("layer color is missing or not an object");
        return false;
    }
    auto component = [&object](const char *key) {
        const int value = object.value(QLatin1String(key)).toInt(-1);
        return value < 0 || value > 65535 ? -1 : value;
    };
    const int red = component("red");
    const int green = component("green");
    const int blue = component("blue");
    if (red < 0 || green < 0 || blue < 0) {
        *error = QStringLiteral("layer color components must be integers "
                                "between 0 and 65535");
        return false;
    }
    color->red = uint16_t(red);
    color->green = uint16_t(green);
    color->blue = uint16_t(blue);
    return true;
}

//! Layer alpha from the project JSON, validated like colorFromJson():
//! an absent value keeps the default, an out-of-range or non-integer value
//! is rejected (the old TinyScheme parser logged "Illegal alpha value in
//! projectfile"). Without this check, values above 65535 would silently
//! wrap on the uint16_t assignment.
bool alphaFromJson(const QJsonValue &value, int *alpha, QString *error)
{
    if (value.isUndefined()) {
        *alpha = kDefaultAlpha;
        return true;
    }
    const int parsed = value.toInt(-1);
    if (parsed < 0 || parsed > 65535) {
        *error = QStringLiteral("layer alpha must be an integer between "
                                "0 and 65535");
        return false;
    }
    *alpha = parsed;
    return true;
}

QString relativeLayerPath(const QString &file, const QString &dir)
{
    if (dir.isEmpty()) {
        return file;
    }
    QString prefix = dir;
    if (!prefix.endsWith(QLatin1Char('/'))) {
        prefix += QLatin1Char('/');
    }
    return file.startsWith(prefix) ? file.mid(prefix.size()) : file;
}

QJsonArray attributesToJson(const gerbv_image_t *image)
{
    QJsonArray array;
    if (!image) {
        return array;
    }
    for (const gerbv_HID_Attribute &attr : image->info.attr_list) {
        QJsonObject object;
        object.insert(QStringLiteral("name"), QString::fromUtf8(attr.name.c_str()));
        switch (attr.type) {
        case HID_Label:
            object.insert(QStringLiteral("type"), QStringLiteral("Label"));
            object.insert(QStringLiteral("value"),
                           QString::fromUtf8(attr.default_val.str_value.c_str()));
            break;
        case HID_Integer:
            object.insert(QStringLiteral("type"), QStringLiteral("Integer"));
            object.insert(QStringLiteral("value"), attr.default_val.int_value);
            break;
        case HID_Real:
            object.insert(QStringLiteral("type"), QStringLiteral("Real"));
            object.insert(QStringLiteral("value"), attr.default_val.real_value);
            break;
        case HID_String:
            object.insert(QStringLiteral("type"), QStringLiteral("String"));
            object.insert(QStringLiteral("value"),
                           QString::fromUtf8(attr.default_val.str_value.c_str()));
            break;
        case HID_Boolean:
            object.insert(QStringLiteral("type"), QStringLiteral("Boolean"));
            object.insert(QStringLiteral("value"), attr.default_val.int_value);
            break;
        case HID_Enum:
            object.insert(QStringLiteral("type"), QStringLiteral("Enum"));
            object.insert(QStringLiteral("value"), attr.default_val.int_value);
            break;
        case HID_Path:
            object.insert(QStringLiteral("type"), QStringLiteral("Path"));
            object.insert(QStringLiteral("value"),
                           QString::fromUtf8(attr.default_val.str_value.c_str()));
            break;
        case HID_Mixed:
            GERB_MESSAGE("HID_Mixed attributes are not supported by the "
                           "project file format; \"%s\" skipped",
                         attr.name.c_str());
            break;
        }
        if (!object.value(QStringLiteral("type")).isNull()) {
            array.append(object);
        }
    }
    return array;
}

bool saveTo(gerbv_project_t &project, const QString &filename,
            QString *error)
{
    QJsonObject root;
    root.insert(QStringLiteral("format"), QString::fromLatin1(kFormatKey));
    root.insert(QStringLiteral("version"), kFormatVersion);
    root.insert(QStringLiteral("renderType"), project.renderType);
    root.insert(QStringLiteral("background"), colorToJson(project.background));

    const QString dir = QFileInfo(filename).absolutePath();
    QJsonArray layers;
    for (int i = 0; i <= project.last_loaded; ++i) {
        gerbv_fileinfo_t *file = project.file[i].get();
        if (!file) {
            continue;
        }
        QJsonObject layer;
        layer.insert(QStringLiteral("file"),
                     relativeLayerPath(QString::fromUtf8(file->fullPathname),
                                       dir));
        layer.insert(QStringLiteral("color"), colorToJson(file->color));
        layer.insert(QStringLiteral("alpha"), file->alpha);
        layer.insert(QStringLiteral("inverted"),
                     file->transform.inverted != 0);
        layer.insert(QStringLiteral("visible"), file->isVisible != 0);
        layer.insert(QStringLiteral("translate"),
                     QJsonArray{file->transform.translateX,
                                file->transform.translateY});
        layer.insert(QStringLiteral("rotation"), file->transform.rotation);
        layer.insert(QStringLiteral("scale"),
                     QJsonArray{file->transform.scaleX,
                                file->transform.scaleY});
        layer.insert(QStringLiteral("mirror"),
                     QJsonArray{file->transform.mirrorAroundX != 0,
                                file->transform.mirrorAroundY != 0});
        const QJsonArray attributes =
            attributesToJson(file->image.get());
        if (!attributes.isEmpty()) {
            layer.insert(QStringLiteral("attributes"), attributes);
        }
        layers.append(layer);
    }
    root.insert(QStringLiteral("layers"), layers);

    QFile handle(filename);
    if (!handle.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        *error = handle.errorString();
        return false;
    }
    handle.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    handle.close();
    return true;
}

} // namespace

namespace projectfile {

bool isGerbvProject(const QString &path)
{
    QFile handle(path);
    if (!handle.open(QIODevice::ReadOnly)) {
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument document =
        QJsonDocument::fromJson(handle.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        return false;
    }
    return document.object().value(QStringLiteral("format")).toString()
        == QLatin1String(kFormatKey);
}

bool open(gerbv_project_t &project, const QString &filename, QString *error)
{
    QFile handle(filename);
    if (!handle.open(QIODevice::ReadOnly)) {
        *error = handle.errorString();
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument document =
        QJsonDocument::fromJson(handle.readAll(), &parseError);
    handle.close();
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        *error = QStringLiteral("%1: %2").arg(filename, parseError.errorString());
        return false;
    }
    const QJsonObject root = document.object();
    if (root.value(QStringLiteral("format")).toString()
        != QLatin1String(kFormatKey)) {
        *error = QStringLiteral("%1: not a QGerbV project file")
                     .arg(filename);
        return false;
    }
    const int version = root.value(QStringLiteral("version")).toInt(1);
    if (version > kFormatVersion) {
        GERB_MESSAGE("The project file \"%s\" is version %d but this copy "
                       "of QGerbV only knows version %d. You may experience "
                       "unexpected results.",
                     qUtf8Printable(filename), version, kFormatVersion);
    }

    const QJsonValue background = root.value(QStringLiteral("background"));
    if (background.isObject()) {
        if (!colorFromJson(background, &project.background, error)) {
            return false;
        }
    }
    const QJsonValue renderType = root.value(QStringLiteral("renderType"));
    if (renderType.isDouble()) {
        const int type = renderType.toInt();
        if (type >= 0 && type < static_cast<int>(gerbv_render_types_t::GERBV_RENDER_TYPE_MAX)) {
            project.renderType = type;
        } else {
            GERB_MESSAGE("Unknown render type %d in project file \"%s\"; "
                           "keeping the current one.",
                         type, qUtf8Printable(filename));
        }
    }

    /* Table colors handed out during the load below (kept for layers whose
     * saved color is missing or invalid) start from the head of the
     * default color table. */
    project.defaultColorIndex = 0;

    const QJsonArray layers = root.value(QStringLiteral("layers")).toArray();
    const QString dir = QFileInfo(filename).absolutePath();
    for (const QJsonValue &layerValue : layers) {
        const QJsonObject layer = layerValue.toObject();
        QString file = layer.value(QStringLiteral("file")).toString();
        if (file.isEmpty()) {
            GERB_MESSAGE("Project layer without a file name in \"%s\"; "
                           "skipped",
                         qUtf8Printable(filename));
            continue;
        }
        if (!QFileInfo(file).isAbsolute()) {
            file = dir + QLatin1Char('/') + file;
        }

        // Attribute strings have value semantics: gerbv_attribute_dup()
        // deep-copies them into the image's own list, so nothing needs
        // to be handed over or freed after the call.
        std::vector<gerbv_HID_Attribute> attributes;
        for (const QJsonValue &attrValue
             : layer.value(QStringLiteral("attributes")).toArray()) {
            const QJsonObject attr = attrValue.toObject();
            gerbv_HID_Attribute entry = {};
            entry.name = attr.value(QStringLiteral("name"))
                             .toString()
                             .toStdString();
            const QString type = attr.value(QStringLiteral("type")).toString();
            const QJsonValue value = attr.value(QStringLiteral("value"));
            if (type == QLatin1String("Label")
                || type == QLatin1String("String")
                || type == QLatin1String("Path")) {
                entry.default_val.str_value = value.toString().toStdString();
                entry.type = type == QLatin1String("Label")   ? HID_Label
                             : type == QLatin1String("String") ? HID_String
                                                               : HID_Path;
            } else if (type == QLatin1String("Integer")
                       || type == QLatin1String("Boolean")
                       || type == QLatin1String("Enum")) {
                entry.default_val.int_value = value.toInt();
                entry.type = type == QLatin1String("Integer") ? HID_Integer
                             : type == QLatin1String("Boolean") ? HID_Boolean
                                                                 : HID_Enum;
            } else if (type == QLatin1String("Real")) {
                entry.default_val.real_value = value.toDouble();
                entry.type = HID_Real;
            } else {
                GERB_MESSAGE("Unknown attribute type \"%s\" in project "
                               "file \"%s\"; skipped",
                             qUtf8Printable(type), qUtf8Printable(filename));
                continue;
            }
            attributes.push_back(entry);
        }

        const int index = project.last_loaded + 1;
        const int opened =
            project.open_image(file.toUtf8().constData(), index, false,
                              attributes.empty() ? nullptr
                                                 : attributes.data(),
                              int(attributes.size()), true);
        if (opened == -1) {
            GERB_MESSAGE("could not read file: %s",
                         qUtf8Printable(file));
            continue;
        }

        gerbv_fileinfo_t *fileInfo = project.file[index].get();
        QJsonObject layerObject = layer;
        if (!colorFromJson(layerObject.value(QStringLiteral("color")),
                           &fileInfo->color, error)) {
            GERB_MESSAGE("Bad color in project file \"%s\"; keeping the "
                           "default.",
                         qUtf8Printable(filename));
        }
        int alpha = kDefaultAlpha;
        if (!alphaFromJson(layerObject.value(QStringLiteral("alpha")),
                           &alpha, error)) {
            GERB_MESSAGE("Illegal alpha value in project file \"%s\"; "
                         "keeping the default.",
                         qUtf8Printable(filename));
        }
        fileInfo->alpha = uint16_t(alpha);
        fileInfo->transform.inverted =
            layerObject.value(QStringLiteral("inverted")).toBool() ? 1 : 0;
        fileInfo->isVisible =
            layerObject.value(QStringLiteral("visible")).toBool(true) ? 1 : 0;
        const QJsonArray translate =
            layerObject.value(QStringLiteral("translate")).toArray();
        if (translate.size() == 2) {
            fileInfo->transform.translateX = translate.at(0).toDouble();
            fileInfo->transform.translateY = translate.at(1).toDouble();
        }
        fileInfo->transform.rotation =
            layerObject.value(QStringLiteral("rotation")).toDouble(0.0);
        const QJsonArray scale = layerObject.value(QStringLiteral("scale")).toArray();
        if (scale.size() == 2) {
            fileInfo->transform.scaleX = scale.at(0).toDouble(1.0);
            fileInfo->transform.scaleY = scale.at(1).toDouble(1.0);
        }
        const QJsonArray mirror =
            layerObject.value(QStringLiteral("mirror")).toArray();
        if (mirror.size() == 2) {
            fileInfo->transform.mirrorAroundX = mirror.at(0).toBool() ? 1 : 0;
            fileInfo->transform.mirrorAroundY = mirror.at(1).toBool() ? 1 : 0;
        }
    }

    /* Restart the color sequence for layers added after this open, despite
     * the index having advanced over the restored layers. */
    project.defaultColorIndex = 0;

    project.project = filename.toStdString();
    return true;
}

bool save(gerbv_project_t &project, QString *error)
{
    if (project.project.empty()) {
        *error = QStringLiteral("The project has no file name yet; use "
                                "\"Save project as...\" first.");
        return false;
    }
    return saveTo(project, QString::fromUtf8(project.project.c_str()), error);
}

bool saveAs(gerbv_project_t &project, const QString &filename, QString *error)
{
    project.project = filename.toStdString();
    return saveTo(project, filename, error);
}

} // namespace projectfile