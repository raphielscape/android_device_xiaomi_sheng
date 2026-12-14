// SPDX-License-Identifier: Apache-2.0
package org.lineageos.sheng.dolby;

import android.media.AudioAttributes;
import android.media.AudioDeviceInfo;
import android.media.AudioPlaybackConfiguration;
import java.util.List;

final class DolbyEqRoute {
  /**
   * Returns the audio session for the EQ, 0 for the output mix, or -1 for no EQ.
   *
   * <p>AudioFlinger suspends output-mix (session 0) effects while an effect is enabled on a
   * player session, and the media effect chain enables its listeners on every music session. An
   * EQ on session 0 therefore never processes media while it plays. Bind to the one active media
   * session when there is one, also on the speaker. With no media player, keep the output mix so
   * the EQ stays available; the next playback change moves it. With several players, only the
   * speaker keeps the output mix.
   */
  static int session(AudioDeviceInfo output, List<AudioPlaybackConfiguration> players) {
    if (!output.isSink() || output.getId() <= 0) return -1;
    boolean speaker = output.getType() == AudioDeviceInfo.TYPE_BUILTIN_SPEAKER;
    int session = -1;
    boolean ambiguous = false;
    for (AudioPlaybackConfiguration player : players) {
      if (!player.isActive() || player.getAudioAttributes().getUsage() != AudioAttributes.USAGE_MEDIA)
        continue;
      var sinks = player.getAudioDeviceInfos();
      if (sinks.size() != 1 || sinks.get(0).getId() != output.getId()) return -1;
      int id = player.getSessionId();
      if (id <= 0 || (session > 0 && session != id)) ambiguous = true;
      else session = id;
    }
    if (ambiguous) return speaker ? 0 : -1;
    return session > 0 ? session : 0;
  }
}
