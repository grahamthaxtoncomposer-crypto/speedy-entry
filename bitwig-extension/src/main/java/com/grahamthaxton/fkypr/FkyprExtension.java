package com.grahamthaxton.fkypr;

import com.bitwig.extension.controller.ControllerExtension;
import com.bitwig.extension.controller.ControllerExtensionDefinition;
import com.bitwig.extension.controller.api.Application;
import com.bitwig.extension.controller.api.ControllerHost;
import com.bitwig.extension.controller.api.InsertionPoint;
import com.bitwig.extension.controller.api.PopupBrowser;
import com.bitwig.extension.controller.api.RemoteConnection;
import com.bitwig.extension.controller.api.RemoteSocket;
import com.bitwig.extension.controller.api.Track;
import com.bitwig.extension.controller.api.TrackBank;
import java.nio.charset.StandardCharsets;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.Deque;
import java.util.List;

/**
 * Puts an imported file's other parts on new tracks. The plug-in connects to port 47391 on this computer and
 * sends "addTracks" followed by one part name per line (Bitwig puts a 4-byte length in front of each message
 * and takes it off). For each name this adds an instrument track at the END of the track list, names it, and
 * puts the plug-in (CLAP) on it with no instrument; the new plug-in takes its part from the plug-in's queue.
 * Existing tracks are never touched.
 *
 * Everything runs on Bitwig's controller thread. Bitwig's objects can only be made in init, so every track's
 * insertion point is made there, and values that are read later are marked as interesting there.
 */
public final class FkyprExtension extends ControllerExtension {
    static final int PORT = 47391;
    static final String CLAP_ID = "com.grahamthaxton.staffpaper";
    static final int MAX_TRACKS = 256;
    static final int WAIT_STEP_MS = 50;
    static final int WAIT_LIMIT_MS = 4000;
    static final int BETWEEN_TRACKS_MS = 700; // each new plug-in takes its part about a second after it starts

    private ControllerHost host;
    private Application app;
    private PopupBrowser popup;
    private TrackBank tracks;
    private Track[] items;
    private InsertionPoint[] ends;
    private final Deque<String> waiting = new ArrayDeque<>();
    private boolean busy;

    FkyprExtension(ControllerExtensionDefinition definition, ControllerHost host) {
        super(definition, host);
    }

    @Override
    public void init() {
        host = getHost();
        app = host.createApplication();
        popup = host.createPopupBrowser();
        popup.exists().markInterested();
        tracks = host.createTrackBank(MAX_TRACKS, 0, 0, true);
        tracks.itemCount().markInterested();
        items = new Track[MAX_TRACKS];
        ends = new InsertionPoint[MAX_TRACKS];
        for (int t = 0; t < MAX_TRACKS; t++) {
            items[t] = (Track) tracks.getItemAt(t);
            items[t].exists().markInterested();
            items[t].name().markInterested();
            ends[t] = items[t].endOfDeviceChainInsertionPoint();
        }
        RemoteSocket socket = host.createRemoteConnection("F--k you, Piano Roll!", PORT);
        socket.setClientConnectCallback(this::connected);
        host.println("F--k you, Piano Roll! track helper: listening on port " + PORT);
    }

    private void connected(RemoteConnection connection) {
        connection.setReceiveCallback(data -> received(new String(data, StandardCharsets.UTF_8)));
    }

    private void received(String text) {
        String[] lines = text.split("\n", -1);
        if (lines.length == 0 || !lines[0].trim().equals("addTracks")) return;
        for (int i = 1; i < lines.length; i++) waiting.add(lines[i].trim());
        if (!busy) next();
    }

    private List<String> trackList() {
        int n = Math.min(MAX_TRACKS, tracks.itemCount().get());
        List<String> out = new ArrayList<>(n);
        for (int t = 0; t < n; t++) out.add(items[t].exists().get() ? items[t].name().get() : "");
        return out;
    }

    private static int firstDifference(List<String> before, List<String> after) {
        int n = Math.min(before.size(), after.size());
        for (int i = 0; i < n; i++) if (!before.get(i).equals(after.get(i))) return i;
        return after.size() > before.size() ? before.size() : -1;
    }

    private void next() {
        String name = waiting.poll();
        if (name == null) { busy = false; return; }
        busy = true;
        int count = tracks.itemCount().get();
        List<String> before = trackList();
        app.createInstrumentTrack(-1); // -1 = after the last track
        waitForTrack(name, count, before, 0);
    }

    private void waitForTrack(String name, int count, List<String> before, int waited) {
        int t = tracks.itemCount().get() > count ? firstDifference(before, trackList()) : -1;
        if (t < 0) {
            if (waited >= WAIT_LIMIT_MS) {
                host.errorln("F--k you, Piano Roll! track helper: Bitwig didn't add a track for \"" + name + "\".");
                host.scheduleTask(this::next, BETWEEN_TRACKS_MS);
                return;
            }
            host.scheduleTask(() -> waitForTrack(name, count, before, waited + WAIT_STEP_MS), WAIT_STEP_MS);
            return;
        }
        if (t >= MAX_TRACKS) {
            host.errorln("F--k you, Piano Roll! track helper: the new track is past the first " + MAX_TRACKS + " tracks.");
            host.scheduleTask(this::next, BETWEEN_TRACKS_MS);
            return;
        }
        // adding a track can open Bitwig's browser to pick an instrument: the instrument is added by hand later
        if (popup.exists().get()) popup.cancel();
        if (!name.isEmpty()) items[t].name().set(name);
        try {
            ends[t].insertCLAPDevice(CLAP_ID);
        } catch (RuntimeException e) {
            host.errorln("F--k you, Piano Roll! track helper: couldn't put the plug-in on \"" + name + "\" (" + e + ").");
        }
        host.scheduleTask(this::next, BETWEEN_TRACKS_MS);
    }

    @Override
    public void flush() {}

    @Override
    public void exit() {}
}
