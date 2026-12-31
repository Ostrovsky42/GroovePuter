# Keep the real transport, mixer and note lifetime owner. Fail on upstream drift.
NR == 1 { print "#include \"experiments/polyphony/probe.h\"" }
/if \(translateChordVoiceAction_\(idx, action\)/ {
    print "      if (idx == 0) Lab::edge(synthVoices_[0], action);"
    edge++
}
/float v = synthVoices_\[0\]->process\(\) \* 0.5f;/ {
    print "      float v = Lab::tapA(synthVoices_[0], i) * 0.5f;"
    a++
    next
}
/float v = synthVoices_\[1\]->process\(\) \* 0.5f;/ {
    print; print "      Lab::observe(1, v);"; b++; next
}
/sample303 \+= dxVoice_->process\(\) \* 0.35f;/ {
    print "      sample303 += Lab::observe(2, dxVoice_->process()) * 0.35f;"
    dx++
    next
}
/sample \+= drumsMix;/ { print "        Lab::observe(3, drumsMix);"; drum++ }
{ print }
END { if (a != 1 || b != 1 || dx != 1 || drum != 1 || edge != 1) exit 1 }
