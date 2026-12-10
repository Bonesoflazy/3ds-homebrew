#!/bin/sh
# Headless tests for the Dream Maker. From Git Bash, in apps/ijusthitmyhead:  sh tools/tests/run_tests.sh
# Builds test pages in a temp folder with files held in memory (nothing in the app folder is changed), runs the
# tests in headless Chrome, and prints any line that isn't a PASS.
# The tests work on their own copies of the dreams, game.txt, models, pictures, steps.txt and a clip, in
# tools/tests/fixtures/ (taken 2026-12-09), and a list of sound names (fixtures/sounds.txt), so the user can change,
# add or delete the real ones freely (their wish). The real dreams are only checked for reading and writing back
# byte for byte (REAL_DREAMS, file_tests.js).
cd "$(dirname "$0")/../.." || exit 1
OUT="$(cygpath -m "${TMP:-/tmp}")/dream_maker_tests"
FIX=tools/tests/fixtures
mkdir -p "$OUT"
{
	echo 'window.DM_FILES = {}; window.ORIG = {}; window.REAL_DREAMS = {};'
	( cd "$FIX" &&
	for f in romfs/dreams/*.txt romfs/game.txt romfs/models/*.txt romfs/audio/steps.txt; do
		printf 'DM_FILES["%s"] = decodeURIComponent(escape(atob("%s")));\n' "$f" "$(base64 -w0 "$f")"
	done &&
	for f in romfs/dreams/*.txt; do printf 'ORIG["%s"] = DM_FILES["%s"];\n' "$(basename "$f" .txt)" "$f"; done &&
	for f in gfx/textures/*.png gfx/objects/*.png; do printf 'DM_FILES["%s"] = "data:image/png;base64,%s";\n' "$f" "$(base64 -w0 "$f")"; done &&
	for f in romfs/video/*.ijv; do printf 'DM_FILES["%s"] = "data:application/octet-stream;base64,%s";\n' "$f" "$(base64 -w0 "$f")"; done )
	# Sounds: only their names matter to the tests.
	grep -v '^#' "$FIX/sounds.txt" | while read -r f; do [ -n "$f" ] && printf 'DM_FILES["%s"] = "sound";\n' "$f"; done
	printf 'window.TEST_OGG = "%s";\n' "$(base64 -w0 tools/tests/tiny.ogg)"   # a 50 ms Ogg Vorbis for the import test
	for f in romfs/dreams/*.txt; do
		printf 'REAL_DREAMS["%s"] = decodeURIComponent(escape(atob("%s")));\n' "$(basename "$f" .txt)" "$(base64 -w0 "$f")"
	done
} > "$OUT/files.js"
JS="file:///$(cygpath -m "$PWD")/tools"
CHROME="/c/Program Files/Google/Chrome/Application/chrome.exe"
[ -x "$CHROME" ] || CHROME="/c/Program Files (x86)/Microsoft/Edge/Application/msedge.exe"
status=0
for t in file_tests ui_tests view_tests things_tests; do
	sed -e "s#<script src=\"dream_maker.js\"></script>#<script src=\"files.js\"></script><script src=\"$JS/dream_maker.js\"></script><script src=\"$JS/tests/$t.js\"></script>#" \
	    -e "s#<script src=\"\(models\|dream_view\|model_maker\).js\"></script>#<script src=\"$JS/\1.js\"></script>#" \
		tools/dream_maker.html > "$OUT/$t.html"
	# The sound import tests wait on decodeAudioData, which runs on another thread that virtual time doesn't wait for:
	# now and then the budget runs out first and the page never reports. Then try again (up to 3 times).
	for try in 1 2 3; do
		# The 3DS view needs WebGL 2: SwiftShader (software) gives it without a GPU.
		"$CHROME" --headless=new --disable-gpu --use-angle=swiftshader --enable-unsafe-swiftshader --allow-file-access-from-files \
			--window-size=1500,900 --virtual-time-budget=15000 \
			--dump-dom "file:///$OUT/$t.html${QUERY:-}" 2>/dev/null | sed -n '/<pre id="out">/,/<\/pre>/p' | sed 's/<[^>]*>//g; s/&gt;/>/g; s/&lt;/</g; s/&amp;/\&/g' > "$OUT/$t.out"
		[ -s "$OUT/$t.out" ] && break
	done
	pass=$(grep -c '^PASS' "$OUT/$t.out"); other=$(grep -v '^IMG ' "$OUT/$t.out" | grep -vc '^PASS')
	echo "$t: $pass passed, $other other"
	grep -v '^PASS' "$OUT/$t.out" | grep -v '^IMG '
	[ "$other" = 0 ] && [ "$pass" -gt 0 ] || status=1
done
exit $status
