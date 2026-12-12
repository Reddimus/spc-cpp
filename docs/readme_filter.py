"""Doxygen input filter that turns README.md into the API site's main page.

GitHub draws Mermaid diagrams and resolves repo-relative links; Doxygen does
neither, so this draws the diagrams with Mermaid's script and points relative
links at GitHub. Images in docs/assets stay relative: Doxygen copies them.
"""

import html
import os
import re
import sys

MERMAID = "https://cdn.jsdelivr.net/npm/mermaid@12.3.0/dist/mermaid.esm.min.mjs"
# Follow the page's dark mode. Without deterministicIds, Mermaid names each
# diagram by the clock, and two drawn in the same millisecond collide.
SETTINGS = "{startOnLoad: true, deterministicIds: true, theme: matchMedia('(prefers-color-scheme: dark)').matches ? 'dark' : 'default'}"

with open(sys.argv[1], encoding="utf-8") as readme:
    text = readme.read()
ref = os.getenv("SPC_DOCS_VERSION") or "main"
for heading in ("## Install and build", "## Supported products", "### Platform notes", "### Starter ZIP", "### vcpkg"):
    anchor = heading.lstrip("# ").lower().replace(" ", "-")
    text = text.replace(f"{heading}\n", f"{heading} {{#{anchor}}}\n")
text = re.sub(
    r"^\[([^\]]+)\]\(https://reddimus\.github\.io/spc-cpp/maps\.mp4\)$",
    lambda link: '\\htmlonly\n<video controls playsinline preload="none" poster="storm.webp" '
    f'src="maps.mp4" aria-label="{html.escape(link[1])}" style="max-width:100%;height:auto">'
    f'<a href="maps.mp4">{html.escape(link[1])}</a></video>\n\\endhtmlonly',
    text, flags=re.M,
)
text = re.sub(
    r"!\[([^\]]+)\]\(docs/assets/([\w.-]+)\)",
    lambda image: f'<a href="{image[2]}"><img src="{image[2]}" alt="{html.escape(image[1])}" '
    'style="max-width:100%;height:auto"></a>',
    text,
)
text = re.sub(r"```mermaid\n(.*?)```", r'\\htmlonly\n<pre class="mermaid">\n\1</pre>\n\\endhtmlonly', text, flags=re.S)
text = re.sub(r"\]\((?![a-z]+:|#)([^)\s]+)\)", rf"](https://github.com/Reddimus/spc-cpp/blob/{ref}/\1)", text)
text = text.replace("https://reddimus.github.io/spc-cpp/examples.html", "examples.html")
print(text)
print(f'\\htmlonly\n<script type="module">import m from "{MERMAID}"; m.initialize({SETTINGS});</script>\n\\endhtmlonly')
