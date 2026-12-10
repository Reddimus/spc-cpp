"""Doxygen input filter that turns README.md into the API site's main page.

GitHub draws Mermaid diagrams and resolves repo-relative links; Doxygen does
neither, so this draws the diagrams with Mermaid's script and points relative
links at GitHub. Images in docs/assets stay relative: Doxygen copies them.
"""

import re
import sys

MERMAID = "https://cdn.jsdelivr.net/npm/mermaid@12.3.0/dist/mermaid.esm.min.mjs"
# Follow the page's dark mode. Without deterministicIds, Mermaid names each
# diagram by the clock, and two drawn in the same millisecond collide.
SETTINGS = "{startOnLoad: true, deterministicIds: true, theme: matchMedia('(prefers-color-scheme: dark)').matches ? 'dark' : 'default'}"

with open(sys.argv[1], encoding="utf-8") as readme:
    text = readme.read()
text = re.sub(r"```mermaid\n(.*?)```", r'\\htmlonly\n<pre class="mermaid">\n\1</pre>\n\\endhtmlonly', text, flags=re.S)
text = re.sub(r"\]\((?![a-z]+:|#|docs/assets/)([^)\s]+)\)", r"](https://github.com/Reddimus/spc-cpp/blob/main/\1)", text)
print(text)
print(f'\\htmlonly\n<script type="module">import m from "{MERMAID}"; m.initialize({SETTINGS});</script>\n\\endhtmlonly')
