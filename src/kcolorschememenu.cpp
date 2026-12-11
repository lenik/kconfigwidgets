/*
    SPDX-FileCopyrightText: 2013 Martin Gräßlin <mgraesslin@kde.org>
    SPDX-FileCopyrightText: 2023 David Redondo <kde@david-redondo.de>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

#include "kcolorschememenu.h"

#include <KActionMenu>
#include <KColorSchemeManager>
#include <KColorSchemeModel>
#include <KConfigGroup>
#include <KLocalizedString>
#include <KSharedConfig>

#include <QActionGroup>
#include <QHash>
#include <QIcon>
#include <QMenu>

#include <algorithm>
#include <utility>
#include <vector>

constexpr int defaultSchemeRow = 0;

namespace
{
struct SchemeEntry {
    QString name;
    QString group;
    QString path;
    QString id;
    QModelIndex index;
};

// Matches KColorSchemeModel::GroupRole (Qt::UserRole + 2) once kcolorscheme
// exposes it. Fall back to reading [General] Group= from the scheme file.
constexpr int ColorSchemeGroupRole = Qt::UserRole + 2;

QString schemeGroupFor(const QModelIndex &index, const QString &path)
{
    const QString fromModel = index.data(ColorSchemeGroupRole).toString();
    if (!fromModel.isEmpty()) {
        return fromModel;
    }
    if (path.isEmpty()) {
        return {};
    }
    const KSharedConfigPtr config = KSharedConfig::openConfig(path, KConfig::SimpleConfig);
    return KConfigGroup(config, QStringLiteral("General")).readEntry(QStringLiteral("Group"), QString());
}
}

KActionMenu *KColorSchemeMenu::createMenu(KColorSchemeManager *manager, QObject *parent)
{
    // Be careful here when connecting to signals. The menu can outlive the manager
    KActionMenu *menu = new KActionMenu(QIcon::fromTheme(QStringLiteral("preferences-desktop-color")), i18n("Color Scheme"), parent);
    QActionGroup *group = new QActionGroup(menu);
    QObject::connect(group, &QActionGroup::triggered, manager, [manager](QAction *action) {
        const QString schemePath = action->data().toString();
        if (schemePath.isEmpty()) {
            // Reset to default
            manager->activateScheme(QModelIndex());
        } else {
            // Prefer Name stored on the action. KXmlGui's KAcceleratorManager may
            // inject accelerators into action texts (see saveSchemeToConfigFile).
            QString schemeName = action->property("colorSchemeName").toString();
            if (schemeName.isEmpty()) {
                schemeName = action->text();
            }
            schemeName = KLocalizedString::removeAcceleratorMarker(schemeName);
            manager->activateScheme(manager->indexForScheme(schemeName));
        }
    });

    const auto model = manager->model();

    auto makeAction =
        [&](QObject *parentObject, const QString &name, const QString &path, const QString &id, const QModelIndex &index) {
            QAction *action = new QAction(name, parentObject);
            action->setData(path);
            action->setProperty("colorSchemeName", name);
            action->setActionGroup(group);
            action->setCheckable(true);
            if (id == manager->activeSchemeId()) {
                action->setChecked(true);
            }
            QObject::connect(menu->menu(), &QMenu::aboutToShow, model, [action, index] {
                if (action->icon().isNull()) {
                    action->setIcon(index.data(KColorSchemeModel::IconRole).value<QIcon>());
                }
            });
            return action;
        };

    // Row 0 is the platform "Default" entry — keep it at the top of the root menu.
    if (model->rowCount() > 0) {
        const QModelIndex index = model->index(defaultSchemeRow, 0);
        const QString name = index.data(KColorSchemeModel::NameRole).toString();
        QAction *defaultAction =
            makeAction(menu, name, index.data(KColorSchemeModel::PathRole).toString(), index.data(KColorSchemeModel::IdRole).toString(), index);
        menu->addAction(defaultAction);
    }

    std::vector<SchemeEntry> entries;
    entries.reserve(std::max(0, model->rowCount() - 1));
    for (int i = 1; i < model->rowCount(); ++i) {
        const QModelIndex index = model->index(i, 0);
        SchemeEntry entry;
        entry.name = index.data(KColorSchemeModel::NameRole).toString();
        entry.path = index.data(KColorSchemeModel::PathRole).toString();
        entry.id = index.data(KColorSchemeModel::IdRole).toString();
        entry.index = index;
        entry.group = schemeGroupFor(index, entry.path);
        entries.push_back(std::move(entry));
    }

    // Sort by group, then by Name= (locale-aware). Ungrouped schemes sort first.
    std::sort(entries.begin(), entries.end(), [](const SchemeEntry &left, const SchemeEntry &right) {
        const int groupCmp = QString::localeAwareCompare(left.group, right.group);
        if (groupCmp != 0) {
            return groupCmp < 0;
        }
        return QString::localeAwareCompare(left.name, right.name) < 0;
    });

    QHash<QString, QMenu *> groupMenus;
    for (const SchemeEntry &entry : entries) {
        QMenu *parentMenu = menu->menu();
        if (!entry.group.isEmpty()) {
            QMenu *subMenu = groupMenus.value(entry.group);
            if (!subMenu) {
                subMenu = parentMenu->addMenu(entry.group);
                groupMenus.insert(entry.group, subMenu);
            }
            parentMenu = subMenu;
        }
        parentMenu->addAction(makeAction(parentMenu, entry.name, entry.path, entry.id, entry.index));
    }

    const auto groupActions = group->actions();
    if (!group->checkedAction() && !groupActions.isEmpty()) {
        // If no (valid) color scheme has been selected we select the default one
        groupActions[defaultSchemeRow]->setChecked(true);
    }

    return menu;
}
