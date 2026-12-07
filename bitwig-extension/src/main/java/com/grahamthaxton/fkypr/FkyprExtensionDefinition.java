package com.grahamthaxton.fkypr;

import com.bitwig.extension.api.PlatformType;
import com.bitwig.extension.controller.AutoDetectionMidiPortNamesList;
import com.bitwig.extension.controller.ControllerExtension;
import com.bitwig.extension.controller.ControllerExtensionDefinition;
import com.bitwig.extension.controller.api.ControllerHost;
import java.util.UUID;

/** Shows in Bitwig's Settings > Controllers as "F--k you, Piano Roll!" / "Track helper". No MIDI ports. */
public final class FkyprExtensionDefinition extends ControllerExtensionDefinition {
    static final UUID ID = UUID.fromString("6f1d2c3a-8b4e-4f5a-9c7d-2e1f0a3b4c5d");

    @Override public String getName() { return "F--k you, Piano Roll! track helper"; }
    @Override public String getAuthor() { return "Graham Thaxton"; }
    @Override public String getVersion() { return "1.0"; }
    @Override public UUID getId() { return ID; }
    @Override public int getRequiredAPIVersion() { return 23; }
    @Override public String getHardwareVendor() { return "F--k you, Piano Roll!"; }
    @Override public String getHardwareModel() { return "Track helper"; }
    @Override public int getNumMidiInPorts() { return 0; }
    @Override public int getNumMidiOutPorts() { return 0; }
    @Override public void listAutoDetectionMidiPortNames(AutoDetectionMidiPortNamesList list, PlatformType platformType) {}

    @Override
    public ControllerExtension createInstance(ControllerHost host) {
        return new FkyprExtension(this, host);
    }
}
