// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Graphics driver check
 */

#include "GpuCheck.h"

#include <QCheckBox>
#include <QDir>
#include <QFile>
#include <QMessageBox>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QRegularExpression>

#include "Application.h"
#include "DesktopServices.h"
#include "settings/SettingsObject.h"

namespace GpuCheck {

bool isSoftwareRenderer(const QString& renderer)
{
    const QString r = renderer.toLower();
    return r.contains("llvmpipe") || r.contains("softpipe") || r.contains("swrast") || r.contains("software rasterizer") ||
           r.contains("gdi generic") || r.contains("microsoft basic render") || r.contains("lavapipe");
}

QString flatpakNvidiaExtension(const QString& driverVersion)
{
    if (driverVersion.isEmpty())
        return {};
    return "org.freedesktop.Platform.GL.nvidia-" + QString(driverVersion).replace('.', '-');
}

static QString nvidiaDriverVersion()
{
#ifdef Q_OS_LINUX
    // /proc is visible inside the Flatpak sandbox; /sys/module may not be
    QFile proc("/proc/driver/nvidia/version");
    if (proc.open(QIODevice::ReadOnly)) {
        auto m = QRegularExpression(R"(Kernel Module(?:\s+for\s+\S+)?\s+([0-9]+(?:\.[0-9]+)+))").match(QString::fromUtf8(proc.readAll()));
        if (m.hasMatch())
            return m.captured(1);
    }
    QFile sys("/sys/module/nvidia/version");
    if (sys.open(QIODevice::ReadOnly))
        return QString::fromUtf8(sys.readAll()).trimmed();
#endif
    return {};
}

const Result& detect()
{
    static Result result;
    static bool done = false;
    if (done)
        return result;
    done = true;

    result.nvidiaDriver = nvidiaDriverVersion();

    QOpenGLContext ctx;
    if (!ctx.create())
        return result;
    QOffscreenSurface surface;
    surface.setFormat(ctx.format());
    surface.create();
    if (!surface.isValid() || !ctx.makeCurrent(&surface))
        return result;
    auto gl = ctx.functions();
    auto str = [gl](GLenum name) {
        auto s = reinterpret_cast<const char*>(gl->glGetString(name));
        return s ? QString::fromUtf8(s) : QString();
    };
    result.renderer = str(GL_RENDERER);
    result.vendor = str(GL_VENDOR);
    result.version = str(GL_VERSION);
    ctx.doneCurrent();

    result.ok = !result.renderer.isEmpty();
    result.software = result.ok && isSoftwareRenderer(result.renderer);
    const QString both = (result.vendor + " " + result.renderer).toLower();
    result.nvidiaUnused = result.ok && !result.software && !result.nvidiaDriver.isEmpty() && !both.contains("nvidia");
#ifdef Q_OS_LINUX
    // in the Flatpak, offloading to NVIDIA only works when the runtime's NVIDIA GL extension is installed
    if (result.nvidiaUnused && DesktopServices::isFlatpak() &&
        QDir("/usr/lib/x86_64-linux-gnu/GL").entryList({ "nvidia-*" }, QDir::Dirs).isEmpty())
        result.nvidiaUnused = false;
#endif
    return result;
}

QString summary()
{
    const auto& r = detect();
    if (!r.ok)
        return QObject::tr("Unknown (could not query OpenGL)");
    QString version = r.version.section(' ', 0, 0);
    QString line = QString("%1 (OpenGL %2)").arg(r.renderer, version);
    if (r.software)
        line += QObject::tr(" – software rendering, very slow!");
    return line;
}

static QString softwareFix(const Result& r)
{
#if defined(Q_OS_WIN)
    Q_UNUSED(r)
    return QObject::tr("Windows is using its basic display driver. Install the graphics driver for your GPU from NVIDIA, AMD or "
                       "Intel (or via Windows Update → Optional updates), then restart your PC.");
#else
    if (DesktopServices::isFlatpak()) {
        if (!r.nvidiaDriver.isEmpty()) {
            const QString ext = flatpakNvidiaExtension(r.nvidiaDriver);
            return QObject::tr("You have an NVIDIA card (driver %1), but the Flatpak is missing the matching NVIDIA driver package, "
                               "so the game draws on the CPU. Open a terminal and run:<br><br>"
                               "<code>flatpak install flathub %2</code><br><br>"
                               "(or just <code>flatpak update</code>), then restart BRTHRHD Client. You need to do this again "
                               "after every NVIDIA driver update, <code>flatpak update</code> does it for you.")
                .arg(r.nvidiaDriver, ext);
        }
        return QObject::tr("The Flatpak's graphics drivers are missing or out of date. Open a terminal and run:<br><br>"
                           "<code>flatpak update</code><br><br>then restart BRTHRHD Client.");
    }
    if (!r.nvidiaDriver.isEmpty())
        return QObject::tr("The NVIDIA driver %1 is loaded but OpenGL is not using it. Reinstalling the NVIDIA driver usually "
                           "fixes this (on Ubuntu: <code>sudo ubuntu-drivers install</code>), then restart your PC.")
            .arg(r.nvidiaDriver);
    return QObject::tr("Your system has no working graphics driver for OpenGL. Install your GPU's driver (on Ubuntu: "
                       "<code>sudo ubuntu-drivers install</code> and <code>sudo apt install mesa-utils libgl1-mesa-dri</code>), "
                       "then restart your PC.");
#endif
}

void runStartupCheck(QWidget* parent)
{
    const auto& r = detect();
    auto settings = APPLICATION->settings();
    qInfo() << "Graphics:" << (r.ok ? r.renderer + " | " + r.vendor + " | " + r.version : QString("no OpenGL context"))
            << "nvidia driver:" << (r.nvidiaDriver.isEmpty() ? QString("none") : r.nvidiaDriver);

    // hybrid laptop: the game would render on the integrated GPU while an NVIDIA one sits idle
    if (r.nvidiaUnused && !settings->get("UseDiscreteGpu").toBool() && !settings->get("BrthrhdDiscreteGpuAuto").toBool()) {
        settings->set("UseDiscreteGpu", true);
        settings->set("BrthrhdDiscreteGpuAuto", true);  // only once, so turning it off again sticks
        qInfo() << "Hybrid graphics detected, turned on 'Use discrete GPU' for games";
    }

    if (!r.software || settings->get("BrthrhdIgnoreSoftwareGl").toBool())
        return;

    QMessageBox box(QMessageBox::Warning, QObject::tr("Your game will be very slow"),
                    QObject::tr("<b>Minecraft would run on your CPU instead of your graphics card</b> (OpenGL renderer: %1). "
                                "That causes the low FPS, lag and freezes.<br><br>%2")
                        .arg(r.renderer.toHtmlEscaped(), softwareFix(r)),
                    QMessageBox::Ok, parent);
    box.setTextFormat(Qt::RichText);
    box.setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto dontAsk = new QCheckBox(QObject::tr("Don't warn me again"), &box);
    box.setCheckBox(dontAsk);
    box.exec();
    if (dontAsk->isChecked())
        settings->set("BrthrhdIgnoreSoftwareGl", true);
}

}  // namespace GpuCheck
