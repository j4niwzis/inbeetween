from pathlib import Path
css=Path('ui/editor.css').read_text()
runtime=Path('build/sk/runtime.js').read_text()
assert '</script' not in runtime.lower()
page=f"""<!doctype html>
<html lang="ru"><head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>Inbetween · 02</title><style>{css}</style></head>
<body><main id="skiff"></main><noscript>Для запуска нужны JavaScript и WebAssembly.</noscript>
<script>{runtime}</script></body></html>"""
Path('build/Inbetween-02.html').write_text(page)
