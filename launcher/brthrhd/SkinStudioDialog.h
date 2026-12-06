// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Platinum: Skin Studio, an in-launcher skin library with 3D preview
 */

#pragma once

#include <QDialog>

#include "ui/lobby/LobbySettings.h"

class PlayerModelWidget;
class QLabel;
class QListWidget;
class QPushButton;

class SkinStudioDialog : public QDialog {
    Q_OBJECT
   public:
    explicit SkinStudioDialog(const LobbyStyle& style, QWidget* parent = nullptr);

    /** Folder of the local skin library. */
    static QString libraryPath();
    /** A valid Minecraft skin is 64x64 (or legacy 64x32). */
    static bool isValidSkin(const QImage& image);

   private:
    void reload(const QString& select = {});
    void showSelected();
    QString selectedPath() const;
    QString addToLibrary(const QImage& image, const QString& baseName);
    void importFile();
    void copyFromPlayer();
    void applyToAccount();

    PlayerModelWidget* m_preview = nullptr;
    QListWidget* m_list = nullptr;
    QLabel* m_info = nullptr;
    QPushButton* m_slim = nullptr;
};
