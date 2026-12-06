#!/bin/sh
# Headless tests for the Dream Maker. From Git Bash, in apps/ijusthitmyhead:  sh tools/tests/run_tests.sh
# Builds test pages in a temp folder with the real dream files, game.txt and pictures held in memory (nothing in the
# app folder is changed), runs file_tests.js and ui_tests.js in headless Chrome, and prints any line that isn't a PASS.
# The tests expect the shipped dreams (garden, hallway, pier); update them when those change on purpose.
cd "$(dirname "$0")/../.." || exit 1
OUT="$(cygpath -m "${TMP:-/tmp}")/dream_maker_tests"
mkdir -p "$OUT"
{
	echo 'window.DM_FILES = {}; window.ORIG = {};'
	for f in romfs/dreams/*.txt romfs/game.txt; do
		printf 'DM_FILES["%s"] = decodeURIComponent(escape(atob("%s")));\n' "$f" "$(base64 -w0 "$f")"
	done
	for f in romfs/dreams/*.txt; do printf 'ORIG["%s"] = DM_FILES["%s"];\n' "$(basename "$f" .txt)" "$f"; done
	for f in gfx/textures/*.png gfx/objects/*.png; do printf 'DM_FILES["%s"] = "data:image/png;base64,%s";\n' "$f" "$(base64 -w0 "$f")"; done
} > "$OUT/files.js"
JS="file:///$(cygpath -m "$PWD")/tools"
CHROME="/c/Program Files/Google/Chrome/Application/chrome.exe"
[ -x "$CHROME" ] || CHROME="/c/Program Files (x86)/Microsoft/Edge/Application/msedge.exe"
status=0
for t in file_tests ui_tests; do
	sed -e "s#<script src=\"dream_maker.js\"></script>#<script src=\"files.js\"></script><script src=\"$JS/dream_maker.js\"></script><script src=\"$JS/tests/$t.js\"></script>#" \
		tools/dream_maker.html > "$OUT/$t.html"
	"$CHROME" --headless=new --disable-gpu --allow-file-access-from-files --window-size=1500,900 --virtual-time-budget=15000 \
		--dump-dom "file:///$OUT/$t.html" 2>/dev/null | sed -n '/<pre id="out">/,/<\/pre>/p' | sed 's/<[^>]*>//g; s/&gt;/>/g; s/&lt;/</g; s/&amp;/\&/g' > "$OUT/$t.out"
	pass=$(grep -c '^PASS' "$OUT/$t.out"); other=$(grep -vc '^PASS' "$OUT/$t.out")
	echo "$t: $pass passed, $other other"
	grep -v '^PASS' "$OUT/$t.out"
	[ "$other" = 0 ] && [ "$pass" -gt 0 ] || status=1
done
exit $status
