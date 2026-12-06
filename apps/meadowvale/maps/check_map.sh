#!/bin/sh
# Compares the maps in source/map.c against maps/reference.txt (the last approved layout)
# and lists every cell that changed. Run it after ANY map edit:
#   sh maps/check_map.sh            -> show differences (exit 1 if any, or if the maps can't be read)
#   sh maps/check_map.sh --approve  -> the current map.c becomes the new reference
cd "$(dirname "$0")/.." || exit 2

extract() {   # every quoted row of each map array in map.c, as "<map>|<row>|<text>"
	awk -F'"' '
		index($0, "map_rows[")  && index($0, "=") { m = "world"; r = 0; next }
		index($0, "home_rows[") && index($0, "=") { m = "home";  r = 0; next }
		m != "" && index($0, "};") { m = ""; next }
		m != "" && $0 ~ /^[ \t]*"/ { print m "|" r "|" $2; r++ }
	' source/map.c
}

extract > maps/.current.txt
if ! grep -q '^world|' maps/.current.txt || ! grep -q '^home|' maps/.current.txt; then
	echo "ERROR: couldn't find both map_rows and home_rows in source/map.c (renamed?). Fix maps/check_map.sh."
	rm -f maps/.current.txt
	exit 2
fi

if [ "$1" = "--approve" ]; then
	mv maps/.current.txt maps/reference.txt
	echo "maps/reference.txt updated ($(grep -c '^world|' maps/reference.txt) world rows, $(grep -c '^home|' maps/reference.txt) house rows)."
	exit 0
fi

awk -F'|' '
	NR == FNR { ref[$1 "|" $2] = $3; next }
	{
		k = $1 "|" $2; seen[k] = 1; old = ref[k]
		if (!(k in ref)) { print $1 " row " $2 ": NEW ROW " $3; bad++; next }
		if (length(old) != length($3)) { print $1 " row " $2 ": length " length(old) " -> " length($3); bad++ }
		n = length(old) > length($3) ? length(old) : length($3)
		for (i = 1; i <= n; i++) {
			a = substr(old, i, 1); b = substr($3, i, 1)
			if (a != b) { print $1 " x=" i - 1 " y=" $2 ": \047" a "\047 -> \047" b "\047"; bad++ }
		}
	}
	END {
		for (k in ref) if (!(k in seen)) { print k ": ROW REMOVED"; bad++ }
		if (bad) { print bad " difference(s). If ALL are intended: sh maps/check_map.sh --approve"; exit 1 }
		print "Maps match maps/reference.txt."
	}
' maps/reference.txt maps/.current.txt
status=$?
rm -f maps/.current.txt
exit $status
