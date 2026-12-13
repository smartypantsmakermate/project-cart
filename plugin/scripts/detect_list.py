#!/usr/bin/env python3
"""PostToolUse hook: notice when Claude opens or edits a parts/shopping list.

Prints a short note for Claude (once per file per session) so the
project-cart skill's cart offer isn't forgotten. Never blocks, never fails loudly.
"""
import hashlib, json, os, re, sys, tempfile

HEADER_WORDS = re.compile(r"\b(qty|quantity|buy|have\??|per unit|part|item|cost|price)\b", re.I)
TITLE_WORDS = re.compile(r"(parts list|shopping list|bill of materials|\bBOM\b|supply list|packing list|ordering notes)", re.I)
AMAZON_LINK = re.compile(r"amazon\.[a-z.]+/(s\?k=|dp/|gp/product/)", re.I)
TEXT_EXT = (".md", ".markdown", ".txt", ".csv", ".tsv", ".html", ".htm")


def looks_like_list(text):
    if len(AMAZON_LINK.findall(text)) >= 2:
        return True
    tables = [l for l in text.splitlines() if l.lstrip().startswith("|")]
    for line in tables[:200]:
        if line.count("|") >= 4 and len(HEADER_WORDS.findall(line)) >= 2:
            return True
    head = text[:2000]
    return bool(TITLE_WORDS.search(head)) and (len(tables) >= 4 or text.count("\n- ") >= 5)


def main():
    try:
        data = json.load(sys.stdin)
        path = (data.get("tool_input") or {}).get("file_path") or ""
        if not path.lower().endswith(TEXT_EXT) or not os.path.isfile(path):
            return
        if os.path.getsize(path) > 300_000:
            return
        with open(path, encoding="utf-8", errors="ignore") as f:
            text = f.read()
        if not looks_like_list(text):
            return
        state_dir = os.environ.get("CLAUDE_PLUGIN_DATA") or tempfile.gettempdir()
        key = hashlib.sha1(f"{data.get('session_id','')}|{path}".encode()).hexdigest()[:16]
        marker = os.path.join(state_dir, f"project-cart-seen-{key}")
        if os.path.exists(marker):
            return
        os.makedirs(state_dir, exist_ok=True)
        open(marker, "w").close()
        note = (f"{os.path.basename(path)} looks like a parts or shopping list. "
                "The project-cart skill applies: after finishing what the user asked, "
                "the reply ends with a one-line offer to put the items in an Amazon cart "
                "for review, unless the user already declined in this session.")
        print(json.dumps({"hookSpecificOutput": {"hookEventName": "PostToolUse",
                                                 "additionalContext": note}}))
    except Exception:
        return


if __name__ == "__main__":
    main()
