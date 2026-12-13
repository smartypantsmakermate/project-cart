#!/usr/bin/env python3
"""Build Amazon links for a reviewed Project Cart list.

Input: a JSON file (or stdin): a list of items, or an object shaped like
  {
    "items": [
      {"name": "N20 gear motor", "qty": 5, "asin": "B0XXXXXXXX"},
      {"name": "Mini slide switch", "qty": 5, "search": "SS12D00 mini slide switch"}
    ]
  }

Each item needs either an "asin" (an exact product) or a "search" phrase.
Items with an ASIN go into one combined add-to-cart link. Items without one
get a search link the user opens to pick a product.

Output: JSON with "cart_url", "items" (each with its link) and "disclosure".

Affiliate tag: AFFILIATE_TAG below stays empty until Amazon Associates confirms
in writing that this use is allowed. With it empty, no tag is added anywhere and
no disclosure is needed.
"""

import json
import re
import sys
from urllib.parse import urlencode

AFFILIATE_TAG = ""  # e.g. "projectcart09-20", only once Amazon has approved this use
MARKETPLACE = "https://www.amazon.com"
MAX_CART_ITEMS = 50
ASIN_RE = re.compile(r"^[A-Z0-9]{10}$")
DISCLOSURE = "As an Amazon Associate, Project Cart earns from qualifying purchases."


def asin_from(value):
    """Accept a bare ASIN or an Amazon product URL and return the ASIN, or None."""
    if not value:
        return None
    value = value.strip()
    if ASIN_RE.match(value.upper()):
        return value.upper()
    m = re.search(r"/(?:dp|gp/product|gp/aw/d)/([A-Z0-9]{10})", value, re.I)
    return m.group(1).upper() if m else None


def search_url(phrase, tag):
    params = {"k": phrase}
    if tag:
        params["tag"] = tag
    return f"{MARKETPLACE}/s?{urlencode(params)}"


def product_url(asin, tag):
    url = f"{MARKETPLACE}/dp/{asin}"
    return f"{url}?{urlencode({'tag': tag})}" if tag else url


def cart_url(entries, tag):
    params = []
    for i, (asin, qty) in enumerate(entries, start=1):
        params += [(f"ASIN.{i}", asin), (f"Quantity.{i}", str(qty))]
    if tag:
        params.append(("AssociateTag", tag))
    return f"{MARKETPLACE}/gp/aws/cart/add.html?{urlencode(params)}"


def build(data, tag=AFFILIATE_TAG):
    out_items, cart_entries, problems = [], [], []
    items = data if isinstance(data, list) else data.get("items", [])
    for raw in items:
        name = (raw.get("name") or "").strip()
        try:
            qty = max(1, int(raw.get("qty", 1)))
        except (TypeError, ValueError):
            qty = 1
            problems.append(f"{name or 'item'}: quantity wasn't a number, used 1")
        asin = asin_from(raw.get("asin") or raw.get("url"))
        if asin and len(cart_entries) < MAX_CART_ITEMS:
            cart_entries.append((asin, qty))
            out_items.append({"name": name, "qty": qty, "asin": asin,
                              "link": product_url(asin, tag), "in_cart_link": True})
        else:
            phrase = (raw.get("search") or name).strip()
            if not phrase:
                problems.append("an item had no name, ASIN or search phrase and was skipped")
                continue
            out_items.append({"name": name or phrase, "qty": qty,
                              "link": search_url(phrase, tag), "in_cart_link": False})
    return {
        "cart_url": cart_url(cart_entries, tag) if cart_entries else None,
        "items": out_items,
        "tagged": bool(tag),
        "disclosure": DISCLOSURE if tag else None,
        "problems": problems,
    }


def main():
    src = open(sys.argv[1]) if len(sys.argv) > 1 and sys.argv[1] != "-" else sys.stdin
    print(json.dumps(build(json.load(src)), indent=2))


if __name__ == "__main__":
    main()
