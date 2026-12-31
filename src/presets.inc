// Built-in presets, in the order the MPC lists them. Changeling::addPrograms() includes this file.
// Anything not named keeps its default: linked channels, an envelope filter with moderate settings, no LFO.

// --- follows your playing ---
add("Changeling", {{kOutput, 2.f}});
add("Vintage Twang", {{kSens1, 6.f}, {kRel1, 0.f}, {kSweep1, 2.1f}, {kCut1, 2.8f}, {kRes1, 7.1f}, {kOutput, 3.f}});
add("Quack Box", {{kSens1, 6.5f}, {kRel1, 1.f}, {kSweep1, 1.2f}, {kCut1, 4.f}, {kRes1, 7.7f}, {kDrive, 3.f}, {kOutput, 3.f}});
add("Slow Bloom", {{kSens1, 6.5f}, {kAtt1, 8.f}, {kRel1, 6.5f}, {kSweep1, 1.9f}, {kCut1, 2.8f}, {kRes1, 4.5f}, {kOutput, 2.f}});
add("Duck & Cover", {{kSens1, 4.5f}, {kRel1, 2.9f}, {kSweep1, -1.f}, {kCut1, 6.5f}, {kRes1, 5.5f}, {kOutput, 2.f}});
add("Trapdoor", {{kSens1, 5.5f}, {kRel1, 4.5f}, {kSweep1, -1.8f}, {kCut1, 8.f}, {kRes1, 6.5f}, {kDrive, 3.f}, {kOutput, 3.f}});
add("Siren Song", {{kSens1, 5.5f}, {kRel1, 4.f}, {kSweep1, 1.1f}, {kCut1, 4.6f}, {kRes1, 9.3f}, {kVca1, 1.f}, {kMix, 70.f}, {kOutput, 3.f}});

// --- gates and chops ---
add("Gate Crasher", {{kMode1, kGate}, {kSens1, 5.5f}, {kRel1, 2.4f}, {kSweep1, 1.7f}, {kCut1, 4.f}, {kRes1, 5.5f}, {kVca1, 1.f}, {kOutput, 3.f}});
add("Stutter 1/16", {{kSens1, 0.f}, {kSweep1, 0.f}, {kCut1, 10.f}, {kRes1, 0.f}, {kSync, 1.f}, {kBeat1, b16}, {kWave1, kSquare}, {kDest1, kToVca}, {kDepth1, 10.f}, {kVca1, 1.f}, {kOutput, 2.f}});
add("Pump 1/4", {{kSens1, 0.f}, {kSweep1, 0.f}, {kCut1, 10.f}, {kRes1, 0.f}, {kSync, 1.f}, {kBeat1, b4}, {kWave1, kUp}, {kDest1, kToVca}, {kDepth1, 10.f}, {kVca1, 1.f}, {kMix, 85.f}, {kOutput, 2.f}});
add("Talking Chop", {{kSens1, 0.f}, {kSweep1, 0.f}, {kCut1, 4.6f}, {kRes1, 7.2f}, {kSync, 1.f}, {kBeat1, b8D}, {kWave1, kDown}, {kDest1, kToBoth}, {kDepth1, 5.f}, {kVca1, 1.f}, {kOutput, 10.f}});

// --- wobbles in time ---
add("Wobble 1/8", {{kSens1, 0.f}, {kSweep1, 0.f}, {kCut1, 4.f}, {kRes1, 6.5f}, {kSync, 1.f}, {kBeat1, b8}, {kDepth1, 4.5f}, {kDrive, 3.f}, {kOutput, 3.f}});
add("Triplet Growl", {{kSens1, 5.f}, {kSweep1, .5f}, {kCut1, 3.6f}, {kRes1, 7.2f}, {kSync, 1.f}, {kBeat1, b8T}, {kDepth1, 5.f}, {kDrive, 8.f}, {kOutput, 3.f}});
add("Half-Time Womp", {{kSens1, 0.f}, {kSweep1, 0.f}, {kCut1, 3.8f}, {kRes1, 7.4f}, {kSync, 1.f}, {kBeat1, b2}, {kWave1, kDown}, {kDepth1, 6.f}, {kDrive, 6.f}, {kOutput, 3.f}});
add("Robot Steps", {{kSens1, 0.f}, {kSweep1, 0.f}, {kCut1, 5.f}, {kRes1, 7.5f}, {kSync, 1.f}, {kBeat1, b16D}, {kWave1, kSquare}, {kDepth1, 3.5f}, {kOutput, 3.f}});
add("Shape Shifter", {{kSens1, 4.5f}, {kSweep1, .6f}, {kCut1, 4.8f}, {kRes1, 6.f}, {kSync, 1.f}, {kBeat1, b4Bars}, {kDepth1, 7.f}, {kOutput, 3.f}});

// --- two sides ---
add("Twin Moons", {{kSens1, 0.f}, {kSweep1, 0.f}, {kCut1, 5.2f}, {kRes1, 6.f}, {kSync, 1.f}, {kBeat1, b1Bar}, {kDepth1, 4.5f}, {kLfoLink, kInvert}, {kOutput, 3.f}});
add("Ghost Pan", {{kSens1, 0.f}, {kSweep1, 0.f}, {kCut1, 9.f}, {kRes1, 1.f}, {kSync, 1.f}, {kBeat1, b2}, {kDest1, kToVca}, {kDepth1, 10.f}, {kVca1, 1.f}, {kLfoLink, kInvert}, {kOutput, 3.f}});
add("Split Personality", {{kLink, 0.f}, {kSync, 1.f}, {kSens1, 5.f}, {kSweep1, .8f}, {kCut1, 3.8f}, {kRes1, 7.f}, {kBeat1, b8}, {kDepth1, 3.f},
                          {kCut2, 5.6f}, {kSweep2, -.8f}, {kRes2, 6.f}, {kBeat2, b8D}, {kDepth2, 3.f}, {kWave2, kDown}, {kOutput, 3.f}});

// --- standing still ---
add("Underwater", {{kSens1, 0.f}, {kSweep1, 0.f}, {kCut1, 4.f}, {kRes1, 4.5f}, {kRate1, 5.f}, {kDepth1, 1.5f}, {kDrive, 3.f}, {kOutput, 2.f}});
add("Old Warmth", {{kSens1, 0.f}, {kSweep1, 0.f}, {kCut1, 7.4f}, {kRes1, 1.f}, {kDrive, 9.f}});
add("Dark Room", {{kSens1, 0.f}, {kSweep1, 0.f}, {kCut1, 4.6f}, {kRes1, 2.5f}, {kDrive, 4.f}, {kOutput, 2.f}});
add("Open (Init)", {{kSweep1, 0.f}, {kCut1, 10.f}, {kRes1, 0.f}});
