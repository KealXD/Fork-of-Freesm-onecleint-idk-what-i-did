// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Graphics driver check: catches the game running on the CPU (software rendering), the most
 *  common cause of very low FPS, and laptops that render on the slow integrated GPU.
 */

#pragma once

#include <QString>

class QWidget;

namespace GpuCheck {

struct Result {
    bool ok = false;  // false: no OpenGL context could be made at all
    QString renderer;
    QString vendor;
    QString version;
    bool software = false;      // llvmpipe, softpipe, Microsoft Basic Render, …
    QString nvidiaDriver;       // version of the loaded NVIDIA kernel driver (Linux), or empty
    bool nvidiaUnused = false;  // NVIDIA driver loaded, but OpenGL runs on another GPU (hybrid laptop)
};

/** Queries the OpenGL driver the launcher (and so the game, which inherits its environment) gets. Cached; GUI thread only. */
const Result& detect();

/** True for renderer strings of drivers that draw on the CPU. */
bool isSoftwareRenderer(const QString& renderer);

/** The NVIDIA GL extension the Flatpak runtime needs for this driver, e.g. org.freedesktop.Platform.GL.nvidia-550-120. */
QString flatpakNvidiaExtension(const QString& driverVersion);

/** One line for the settings page, e.g. "NVIDIA GeForce RTX 3060 (OpenGL 4.6)". */
QString summary();

/** Runs after start-up: warns about software rendering and turns on the discrete GPU on hybrid laptops. */
void runStartupCheck(QWidget* parent);

}  // namespace GpuCheck
