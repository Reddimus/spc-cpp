"""Doxygen input filter that turns README.md into the API site's main page.

GitHub draws Mermaid diagrams and resolves repo-relative links; Doxygen does
neither, so this draws the diagrams with Mermaid's script and points relative
links at GitHub. Images stay relative: Doxygen copies them from IMAGE_PATH.
"""

import re
import sys

MERMAID = "https://cdn.jsdelivr.net/npm/mermaid@12.3.0/dist/mermaid.esm.min.mjs"

with open(sys.argv[1], encoding="utf-8") as readme:
    text = readme.read()
text = re.sub(r"```mermaid\n(.*?)```", r'\\htmlonly\n<pre class="mermaid">\n\1</pre>\n\\endhtmlonly', text, flags=re.S)
text = re.sub(r"\]\((?![a-z]+:|#|docs/assets/)([^)\s]+)\)", r"](https://github.com/Reddimus/spc-cpp/blob/main/\1)", text)
print(text)
# Doxygen's pages follow the system's dark mode, so the diagrams do too.
DARK = "matchMedia('(prefers-color-scheme: dark)').matches"
print(f'\\htmlonly\n<script type="module">import m from "{MERMAID}"; m.initialize({{startOnLoad: true, theme: {DARK} ? "dark" : "default"}});</script>\n\\endhtmlonly')
