// Round-trip test for the JSON project file format: build a project
// (gerber + drill layer, transforms, flags, parser attributes), save it,
// reload it into a fresh project and compare everything.
//
// Run from ctest as project_file_roundtrip; argv[1] is the directory of
// the test input files.
#include <QFile>
#include <QFileInfo>
#include <QString>
#include <QTemporaryDir>

#include <cmath>
#include <cstdio>
#include <cstring>

#include "ProjectFile.h"
#include "gerbv.h"

static int failures = 0;

static void check(bool ok, const char *what)
{
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

static bool near(double a, double b)
{
    return std::fabs(a - b) < 1e-9;
}

int main(int argc, char *argv[])
{
    if (argc < 2) {
        std::printf("usage: %s <inputs dir>\n", argv[0]);
        return 1;
    }
    const QString inputsDir =
        QFileInfo(QString::fromLocal8Bit(argv[1])).absoluteFilePath();

    QTemporaryDir tmp;
    if (!tmp.isValid()) {
        std::printf("FAIL: cannot create temporary directory\n");
        return 1;
    }
    const QString layer0 = tmp.filePath(QStringLiteral("layA.gbr"));
    if (!QFile::copy(inputsDir + QStringLiteral("/test-aperture-circle-1.gbx"),
                     layer0)) {
        std::printf("FAIL: cannot stage layer 0 into the temp dir\n");
        return 1;
    }
    const QString drill =
        inputsDir + QStringLiteral("/test-drill-trailing-zero-suppression.exc");

    gerbv_project_t *p = gerbv_create_project();
    p->execname = g_strdup("gerbv");
    p->execpath = g_strdup("/tmp");
    gerbv_open_layer_from_filename_with_color(p, qUtf8Printable(layer0),
                                              65535, 0, 0, 65535);
    gerbv_open_layer_from_filename_with_color(p, qUtf8Printable(drill),
                                              0, 65535, 0, 65535);

    gerbv_fileinfo_t *f0 = p->file[0];
    gerbv_fileinfo_t *f1 = p->file[1];
    f0->transform.translateX = 0.0125;
    f0->transform.translateY = -0.25;
    f0->transform.rotation = 0.3;
    f0->transform.scaleX = 1.5;
    f0->transform.scaleY = 0.75;
    f0->transform.mirrorAroundX = 1;
    f0->transform.mirrorAroundY = 0;
    f0->transform.inverted = 1;
    f0->alpha = 12345;
    f0->isVisible = 0;
    f1->transform.rotation = -0.125;
    p->background.red = 10;
    p->background.green = 20;
    p->background.blue = 30;
    for (int i = 0; i < f1->image->info->n_attr; ++i) {
        if (std::strcmp(f1->image->info->attr_list[i].name,
                        "zero_suppression") == 0) {
            f1->image->info->attr_list[i].default_val.int_value = 2;
        }
        if (std::strcmp(f1->image->info->attr_list[i].name, "autodetect")
            == 0) {
            f1->image->info->attr_list[i].default_val.int_value = 0;
        }
        if (std::strcmp(f1->image->info->attr_list[i].name, "digits") == 0) {
            f1->image->info->attr_list[i].default_val.int_value = 3;
        }
    }
    p->renderType = GERBV_RENDER_TYPE_CAIRO_HIGH_QUALITY;

    const QString projectFile = tmp.filePath(QStringLiteral("round.gvp"));
    QString error;
    if (!projectfile::saveAs(p, projectFile, &error)) {
        std::printf("FAIL saveAs: %s\n", qUtf8Printable(error));
        return 1;
    }
    check(projectfile::isGerbvProject(projectFile), "isGerbvProject(saved)");
    check(!projectfile::isGerbvProject(layer0), "isGerbvProject(gerber)");

    gerbv_project_t *q = gerbv_create_project();
    if (!projectfile::open(q, projectFile, &error)) {
        std::printf("FAIL open: %s\n", qUtf8Printable(error));
        return 1;
    }
    check(q->last_loaded == 1, "two layers loaded");
    check(q->background.red == 10 && q->background.green == 20
              && q->background.blue == 30,
          "background color");
    check(q->renderType == GERBV_RENDER_TYPE_CAIRO_HIGH_QUALITY,
          "renderType");
    check(QString::fromUtf8(q->project) == projectFile,
          "project file name remembered");

    const gerbv_fileinfo_t *g0 = q->file[0];
    const gerbv_fileinfo_t *g1 = q->file[1];
    check(g0 && g1, "both layer infos present");
    if (!g0 || !g1) {
        std::printf("RESULT: FAIL (%d)\n", failures + 1);
        return 1;
    }
    check(g0->color.red == 65535 && g0->color.green == 0 && g0->color.blue == 0,
          "layer 0 color");
    check(near(g0->transform.translateX, 0.0125)
              && near(g0->transform.translateY, -0.25),
          "layer 0 translate");
    check(near(g0->transform.rotation, 0.3) && near(g0->transform.scaleX, 1.5)
              && near(g0->transform.scaleY, 0.75),
          "layer 0 rotation/scale");
    check(g0->transform.mirrorAroundX == 1 && g0->transform.mirrorAroundY == 0
              && g0->transform.inverted == 1 && g0->alpha == 12345
              && g0->isVisible == 0,
          "layer 0 flags/alpha/visibility");
    check(near(g1->transform.rotation, -0.125), "layer 1 rotation");
    check(QString::fromUtf8(g0->fullPathname).endsWith(QLatin1String("layA.gbr")),
          "relative layer path resolved against project dir");
    check(QString::fromUtf8(g1->fullPathname).endsWith(
              QLatin1String("test-drill-trailing-zero-suppression.exc")),
          "absolute layer path kept");

    int zeroSuppression = -1;
    int digits = -1;
    int autodetect = -1;
    for (int i = 0; i < g1->image->info->n_attr; ++i) {
        if (std::strcmp(g1->image->info->attr_list[i].name,
                        "zero_suppression") == 0) {
            zeroSuppression = g1->image->info->attr_list[i].default_val.int_value;
        }
        if (std::strcmp(g1->image->info->attr_list[i].name, "digits") == 0) {
            digits = g1->image->info->attr_list[i].default_val.int_value;
        }
        if (std::strcmp(g1->image->info->attr_list[i].name, "autodetect")
            == 0) {
            autodetect = g1->image->info->attr_list[i].default_val.int_value;
        }
    }
    check(zeroSuppression == 2, "drill attribute zero_suppression=2 survived");
    check(digits == 3, "drill attribute digits=3 survived");
    check(autodetect == 0, "drill attribute autodetect=0 survived");

    gerbv_destroy_project(p);
    gerbv_destroy_project(q);
    std::printf(failures ? "RESULT: FAIL (%d)\n" : "RESULT: PASS\n",
                failures);
    return failures ? 1 : 0;
}