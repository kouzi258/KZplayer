#ifndef PLAYBACKPREFERENCESDIALOG_H
#define PLAYBACKPREFERENCESDIALOG_H

#include "playback_state/playbackstatestore.h"
#include <QDialog>

class PlaybackPreferencesWidget;

class PlaybackPreferencesDialog final : public QDialog
{
public:
    PlaybackPreferencesDialog(const PlaybackPreferences& preferences, bool writable,
                              QWidget* parent = nullptr);
    PlaybackPreferences preferences() const;

private:
    PlaybackPreferencesWidget* m_editor;
};

#endif
