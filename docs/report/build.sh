#!/bin/sh
# docs/report/build.sh - report.html -> report.pdf in the repository root.
# Owner: Xen Andrey (Operations and report).
# Needs Google Chrome or Chromium (not needed by make: the PDF is committed).

cd "$(dirname "$0")/../.." || exit 1
for b in google-chrome chromium chromium-browser; do
    command -v "$b" > /dev/null && BROWSER=$b && break
done
[ -n "$BROWSER" ] || { echo "build.sh: install google-chrome or chromium"; exit 1; }

"$BROWSER" --headless --disable-gpu --no-sandbox --no-pdf-header-footer \
    --print-to-pdf="$PWD/report.pdf" "file://$PWD/docs/report/report.html" 2>/dev/null
echo "build.sh: report.pdf written ($(pdfinfo report.pdf 2>/dev/null | awk '/^Pages/ {print $2}') pages)"
