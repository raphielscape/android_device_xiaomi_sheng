// SPDX-License-Identifier: Apache-2.0
package org.lineageos.sheng.dolby;

import android.content.SharedPreferences;
import android.media.AudioAttributes;
import android.media.AudioDeviceInfo;
import android.media.AudioPlaybackConfiguration;
import android.media.audiofx.Equalizer;
import android.os.Handler;
import java.util.List;

/** Run with test_dolby_eq.py. Device IDs and playback sessions are independent. */
public final class DolbyEqTest {
  private static AudioPlaybackConfiguration player(int session, AudioDeviceInfo... devices) {
    return new AudioPlaybackConfiguration(true, new AudioAttributes(1), List.of(devices), session);
  }

  // Independent statement of the route contract, checked against every list of up to three
  // players built from the values below.
  private static int expected(AudioDeviceInfo output, List<AudioPlaybackConfiguration> players) {
    if (!output.isSink() || output.getId() <= 0) return -1;
    var sessions = new java.util.HashSet<Integer>();
    for (var p : players) {
      if (!p.isActive() || p.getAudioAttributes().getUsage() != AudioAttributes.USAGE_MEDIA) continue;
      if (!p.getAudioDeviceInfos().equals(List.of(output))) return -1;
      sessions.add(p.getSessionId());
    }
    boolean speaker = output.getType() == AudioDeviceInfo.TYPE_BUILTIN_SPEAKER;
    if (sessions.isEmpty()) return 0;
    int only = sessions.size() == 1 ? sessions.iterator().next() : 0;
    if (only > 0) return only;
    return speaker ? 0 : -1;
  }

  private static void exhaustiveRoutes(AudioDeviceInfo speaker, AudioDeviceInfo headset) {
    var choices = new java.util.ArrayList<AudioPlaybackConfiguration>();
    for (boolean on : new boolean[] {false, true})
      for (int usage : new int[] {1, 4})
        for (var sinks : List.of(List.of(speaker), List.of(headset), List.of(speaker, headset)))
          for (int session : new int[] {0, 93, 94})
            choices.add(new AudioPlaybackConfiguration(on, new AudioAttributes(usage), sinks, session));
    int checks = 0;
    for (var output : List.of(speaker, headset, new AudioDeviceInfo(0, 2, true), new AudioDeviceInfo(7, 2, false)))
      for (int n = 0; n <= 3; n++) {
        int[] index = new int[n];
        while (true) {
          var players = new java.util.ArrayList<AudioPlaybackConfiguration>();
          for (int i : index) players.add(choices.get(i));
          int got = DolbyEqRoute.session(output, players);
          if (got != expected(output, players))
            throw new AssertionError(output + " " + players + " -> " + got);
          // Never park the EQ on the output mix while exactly one media session plays there.
          if (got == 0 && expected(output, players) == 0)
            for (var p : players)
              if (p.isActive() && p.getAudioAttributes().getUsage() == 1 && p.getSessionId() > 0
                  && players.stream().filter(q -> q.isActive() && q.getAudioAttributes().getUsage() == 1)
                      .allMatch(q -> q.getSessionId() == p.getSessionId()))
                throw new AssertionError("single media session parked on session 0: " + players);
          checks++;
          int k = n - 1;
          while (k >= 0 && ++index[k] == choices.size()) index[k--] = 0;
          if (k < 0) break;
        }
      }
    System.out.println("route checks: " + checks);
  }

  public static void main(String[] args) {
    var speaker = new AudioDeviceInfo(7, 2, true);
    var headset = new AudioDeviceInfo(14, 22, true);
    var active = player(93, headset);
    assert DolbyEqRoute.session(speaker, List.of()) == 0;
    // No media player: keep the output mix so the EQ stays available on every output.
    assert DolbyEqRoute.session(headset, List.of()) == 0;
    assert DolbyEqRoute.session(headset, List.of(active, active)) == 93;
    assert DolbyEqRoute.session(headset, List.of(active, player(94, headset))) == -1;
    assert DolbyEqRoute.session(headset, List.of(player(0, headset))) == -1;
    assert DolbyEqRoute.session(headset, List.of(player(93))) == -1;
    assert DolbyEqRoute.session(headset, List.of(player(93, speaker))) == -1;
    assert DolbyEqRoute.session(headset, List.of(player(93, headset, speaker))) == -1;
    var paused = new AudioPlaybackConfiguration(false, new AudioAttributes(1), List.of(headset), 2);
    var alert = new AudioPlaybackConfiguration(true, new AudioAttributes(4), List.of(headset), 2);
    assert DolbyEqRoute.session(headset, List.of(paused, alert, active)) == 93;
    // AudioFlinger suspends session-0 effects while a player session has an enabled effect, so
    // a single speaker player must get its own session (YouTube trace: session 89, EQ suspended).
    assert DolbyEqRoute.session(speaker, List.of(player(89, speaker))) == 89;
    assert DolbyEqRoute.session(speaker, List.of(player(89, speaker), player(90, speaker))) == 0;
    assert DolbyEqRoute.session(speaker, List.of(player(0, speaker))) == 0;
    assert DolbyEqRoute.session(speaker, List.of(player(89, headset))) == -1;
    exhaustiveRoutes(speaker, headset);

    var eq = new ShengTone(new Handler(), new SharedPreferences(), () -> {});
    eq.activate(3, 7, 0);
    var old = Equalizer.last;
    eq.activate(3, 14, 93);
    var current = Equalizer.last;
    assert old.released && !old.enabled && current.session == 93 && current.enabled;
    eq.setPreset(0);
    assert eq.getState(3).preset == 0;
    eq.setBand(0, -171);
    assert eq.getState(3).levels[0] == -200;
    eq.setBand(0, 176);
    assert eq.getState(3).levels[0] == 200 && eq.getState(3).preset == -1;
    long attachment = eq.getState(3).attachment;
    eq.activate(3, 14, 93);
    assert current == Equalizer.last;
    eq.activate(3, 15, 93);
    assert current.released && eq.getState(3).attachment != attachment;
    assert eq.getState(3).levels[0] == 200;
    Equalizer.last.ignore = true;
    eq.setBand(0, 400);
    assert eq.getState(3) == null && Equalizer.last.released;
    eq.activate(3, 15, 94);
    assert eq.getState(3).levels[0] == 200 && Equalizer.last.session == 94;
    eq.activate(3, 15, -1);
    assert eq.getState(3) == null && Equalizer.last.released;
    eq.activate(1, 0, 0);
    assert eq.getState(1) != null && Equalizer.last.session == 0;

    // Playback moves the EQ to another session on the same output. The curve follows, and an
    // open editor stays valid: no null state and the same attachment.
    var watched = new ShengTone[1];
    var nulls = new int[1];
    var tone = new ShengTone(new Handler(), new SharedPreferences(), () -> {
      if (watched[0] != null && watched[0].getState(3) == null) nulls[0]++;
    });
    watched[0] = tone;
    tone.activate(3, 7, 0);
    tone.setBand(0, 300);
    var idle = Equalizer.last;
    long kept = tone.getState(3).attachment;
    nulls[0] = 0;
    tone.activate(3, 7, 89);
    assert idle.released && Equalizer.last != idle && Equalizer.last.session == 89 && Equalizer.last.enabled;
    assert nulls[0] == 0 && tone.getState(3).attachment == kept && tone.getState(3).levels[0] == 300;
    var playing = Equalizer.last;
    tone.activate(3, 7, 0);
    assert playing.released && Equalizer.last.session == 0;
    assert nulls[0] == 0 && tone.getState(3).attachment == kept && tone.getState(3).levels[0] == 300;
    System.out.println("PASS Dolby EQ routes, session changes, readback, restore and other effects");
  }
}
