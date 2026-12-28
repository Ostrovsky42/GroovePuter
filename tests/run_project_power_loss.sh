#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
out="${OUT:-$root/build/p77-storage/full}"
mkdir -p "$out/mock"
out="$(cd "$out" && pwd)"
# Use the real Cardputer storage adapter over the SDL filesystem. These three
# board include files supply no symbols needed by the host implementation.
touch "$out/mock/"{M5Cardputer,SPI,SD}.h
cat > "$out/power.mk" <<'MAKE'
include ../tests/seqtrak_sdl.mk
FLAGS += -I$(OUT)/mock
$(foreach file,../src/sampler/sample_scene_persistence.cpp ../scene_storage_cardputer.cpp ../tests/test_project_power_loss.cpp,$(eval $(call compile,$(file))))
$(OUT)/felucca_analog_c.o: ../src/dsp/felucca_analog_c.c
	$(CC) -std=c11 -O1 -I.. -c $< -o $@
$(OUT)/test_project_power_loss: $(OUT)/test_project_power_loss.cpp.o $(OUT)/scene_storage_cardputer.cpp.o $(OUT)/sample_scene_persistence.cpp.o $(OBJECTS) $(OUT)/felucca_analog_c.o
	$(CXX) $^ $(SDL_LIBS) $(SDL_GFX_LIBS) -o $@
MAKE
bin="$out/test_project_power_loss"
make -s -C "$root/platform_sdl" -f "$out/power.mk" OUT="$out" -j2 "$bin"
work="$(mktemp -d "$out/restarts.XXXXXX")"
trap 'rm -rf "$work"' EXIT
ulimit -c 0
for backend in card sdl; do
  mkdir "$work/$backend"
  (cd "$work/$backend" && "$bin" "$backend" seed copy none) >"$out/$backend-seed.log"
  for initial in empty staged; do
    mkdir "$work/current"
    (cd "$work/current" && "$bin" "$backend" "$initial" none none) >"$out/$backend-$initial.log"
    rm -rf "$work/current"
  done
  for fault in missing broken-main broken-backup no-pointer unreadable valid-auto valid-main; do
    echo "Boot $backend $fault"
    cp -R "$work/$backend" "$work/current"
    (
      cd "$work/current"
      scenes=.
      if [[ $backend == card ]]; then scenes=grooveputer/scenes; fi
      pointer="$scenes/grooveputer_scene_name.txt"
      json="$scenes/source.json"
      rm -f "$json.bak" "$pointer.bak"
      if [[ $fault != broken-main && $fault != unreadable ]]; then mv "$pointer" "$pointer.bak"; fi
      case "$fault" in
        missing) rm "$json" ;;
        broken-main|broken-backup) echo '{' >"$json"; echo '{' >"$scenes/source.auto.json" ;;
        no-pointer) rm "$pointer.bak"; echo '{' >"$scenes/grooveputer_scene.json" ;;
        unreadable) rm "$json"; mkdir "$json" ;;
        valid-auto) cp "$json" "$scenes/source.auto.json"; echo '{' >"$json" ;;
      esac
      if [[ $fault == valid-* ]]; then
        "$bin" "$backend" valid "${fault#valid-}" none
        [[ $(cat "$pointer") == source ]]
      else
        cp -R . "$work/intact"
        "$bin" "$backend" broken "$fault" none
        diff -qr "$work/intact" .
        rm -rf "$work/intact"
      fi
    ) >"$out/$backend-boot-$fault.log"
    rm -rf "$work/current"
  done
  for retry in save load; do
    cp -R "$work/$backend" "$work/current"
    (cd "$work/current" && "$bin" "$backend" retry "$retry" none) >"$out/$backend-retry-$retry.log"
    rm -rf "$work/current"
  done
  for phase in page pointer; do
    mkdir "$work/current"
    (
      cd "$work/current"
      status=0
      "$bin" "$backend" first-cut copy "$phase" || status=$?
      [[ $status == 86 ]]
      if [[ $phase == pointer ]]; then
        scenes=.
        if [[ $backend == card ]]; then scenes=grooveputer/scenes; fi
        pointer="$scenes/grooveputer_scene_name.txt"
        mv "$pointer" "$work/first.pointer"
        cp -R . "$work/intact"
        "$bin" "$backend" broken missing "$phase"
        diff -qr "$work/intact" .
        rm -rf "$work/intact"
        mv "$work/first.pointer" "$pointer"
      fi
      "$bin" "$backend" first-boot copy "$phase"
    ) >"$out/$backend-first-$phase.log"
    rm -rf "$work/current"
  done
  for kind in copy replace save auto; do
    phases=(writing page done cleanup)
    if [[ $kind != auto ]]; then phases+=(pointer-gap pointer); fi
    if [[ $kind == copy || $kind == replace ]]; then phases+=(intent); fi
    if [[ $kind == save || $kind == replace ]]; then phases+=(stage); fi
    for phase in "${phases[@]}"; do
      echo "Testing $backend $kind at $phase"
      cp -R "$work/$backend" "$work/current"
      (
        cd "$work/current"
        status=0
        "$bin" "$backend" cut "$kind" "$phase" || status=$?
        [[ $status == 86 ]] || { echo "expected exit 86, got $status" >&2; exit 1; }
        if [[ $kind == copy && ( $phase == pointer || $phase == pointer-gap ) ]]; then
          scenes=.
          if [[ $backend == card ]]; then scenes=grooveputer/scenes; fi
          pointer="$scenes/grooveputer_scene_name.txt"
          # Only an actual gap (old pointer in .bak, new pointer in .tmp)
          # permits rollback. A damaged selection cannot authorize deletion.
          if [[ $phase == pointer ]]; then
            affected="$pointer"
          else
            affected="$pointer.tmp"
          fi
          cp -R . "$work/intact"
          for fault in unreadable empty truncated foreign source extra missing; do
            case "$fault" in
              unreadable)
                chmod 000 "$affected"
                # root can still read mode 000. Use a directory in that case.
                if [[ -r $affected ]]; then rm "$affected"; mkdir "$affected"; fi ;;
              empty) : >"$affected" ;;
              truncated) printf tar >"$affected" ;;
              foreign) printf neighbor >"$affected" ;;
              source) printf source >"$affected" ;;
              extra) printf 'target\nother' >"$affected" ;;
              missing) rm "$affected" ;;
            esac
            "$bin" "$backend" broken "$fault" "$phase"
            if [[ $fault == unreadable && -f $affected ]]; then
              chmod 644 "$affected"
              cmp "$work/intact/$affected" "$affected"
            else
              rm -rf "$affected"
              cp "$work/intact/$affected" "$affected"
            fi
            diff -qr "$work/intact" .
          done
          rm -rf "$work/intact"
        fi
        if [[ $kind == copy && ( $phase == page || $phase == pointer ) ]]; then
          cp -R . "$work/intact"
          for fault in bad-crc unreadable; do
            "$bin" "$backend" "$fault" "$kind" "$phase"
            diff -qr "$work/intact" .
          done
          rm -rf "$work/intact"
        fi
        if [[ $kind == replace && ( $phase == page || $phase == pointer ) ]]; then
          status=0
          "$bin" "$backend" interrupt-recovery "$kind" "$phase" || status=$?
          [[ $status == 86 ]] || { echo "recovery cut failed, got $status" >&2; exit 1; }
        fi
        "$bin" "$backend" boot1 "$kind" "$phase"
        scenes=.
        if [[ $backend == card ]]; then scenes=grooveputer/scenes; fi
        compare_project() {
          local name="$1" old="$work/$backend"
          cmp "$old/$scenes/$name.json" "$scenes/$name.json"
          diff -qr "$old/grooveputer/patterns/$name" "grooveputer/patterns/$name"
          diff -qr "$old/grooveputer/projects/$name" "grooveputer/projects/$name"
        }
        compare_project neighbor
        if [[ $kind == copy || $kind == replace ]]; then compare_project source; fi
        "$bin" "$backend" boot2 "$kind" "$phase"
        compare_project neighbor
        if [[ $kind == copy || $kind == replace ]]; then compare_project source; fi
      ) >"$out/$backend-$kind-$phase.log"
      rm -rf "$work/current"
    done
  done
done
echo "Save, Save As and autosave power cuts with two cold boots: PASS"
