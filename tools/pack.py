from pathlib import Path
import sys
css=Path('ui/editor.css').read_text()
runtime=Path(sys.argv[1]).read_text()
assert '</script' not in runtime.lower()
page=f"""<!doctype html>
<html lang="en"><head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>Inbetween · 02</title><style>{css}</style></head>
<body><main id="skiff"></main><noscript>JavaScript and WebAssembly are required.</noscript>
<script>{runtime}</script></body></html>"""
Path(sys.argv[2]).write_text(page)
