  const int first = afterG - o.phraseBars;
  auto& song = scene.songs[songSlot];
  auto dump = [&](const char* label,int from,int count) {
    *o.trace << "{\"name\":\"" << label << "\",\"n\":" << count << ",\"recipe\":" << recipe << ",\"attempt\":" << k << "}\n";
    for(int i=0;i<count;i++)barEventsJson(scene,from+i,o,engine,recipe,k,i);
  };
  if(o.phraseBars==8) {
    dump("NATIVE8",first,8);
    const auto original8=song;
    const int dest8=song.length;
    if(EnergyCurve::apply(song,EnergyCurve::genreCurve(9),first,8,dest8)!=EnergyCurve::Status::Ok)std::abort();
    dump("NATIVE_FORM32",dest8,32);
    song=original8;
  } else {
  dump("SOURCE",first,4);
  UI::showToast("",0); display.update(); gfx.toasts.clear();
  auto d=key('d');display.handleEvent(d);
  for(int i=0;i<3;++i)display.update();
  const int grow = song.length-afterG;
  const std::string outcome=gfx.toasts.empty()?"none":gfx.toasts.back();
  std::printf("RESULT %d %d %d %d %d %s\n",o.graph,recipe,k,first,grow,outcome.c_str());
  dump("AFTER",first,4);
  if(grow==8)dump("GROW",first,12);
  const Song original=song;
  auto form=[&](const char* label,EnergyCurve::Curve curve,int width){
    song=original;
    const int dest=song.length;
    if(EnergyCurve::apply(song,curve,first,width,dest)!=EnergyCurve::Status::Ok)std::abort();
    dump(label,dest,EnergyCurve::totalBars(curve));
  };
  using P=EnergyCurve::Preset;
  auto main=EnergyCurve::presetCurve(P::Main);
  main.sections[0].bars=main.sections[1].bars=4;
  form("MAIN8",main,4);
  form("MAIN16",EnergyCurve::presetCurve(P::Main),4);
  form("BUILD20",EnergyCurve::presetCurve(P::Build),4);
  form("DROP20",EnergyCurve::presetCurve(P::Drop),4);
  form("BREAK16",EnergyCurve::presetCurve(P::Break),4);
  auto curve=EnergyCurve::genreCurve(9);
  curve.sections[3].bars=curve.sections[5].bars=4;
  form("CUSTOM24",curve,4);
  curve.sections[3].bars=8;
  form("CUSTOM28",curve,4);
  form("HOUSE32",EnergyCurve::genreCurve(9),4);
  if(grow==8)form("GROW_FORM32",EnergyCurve::genreCurve(9),8);
  song=original;
  }
