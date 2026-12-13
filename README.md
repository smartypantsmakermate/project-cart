# Project Cart

A Claude plugin that turns the shopping or parts list in your chat or project into an Amazon cart you review before you buy.

Website: https://smartypantsmakermate.github.io/project-cart/

## Install

**Claude Code**

```
/plugin install project-cart --marketplace smartypantsmakermate/project-cart
```

Or add the marketplace first with `/plugin marketplace add smartypantsmakermate/project-cart`, then install `project-cart` from `/plugin`.

**Claude desktop app:** add the plugin marketplace `smartypantsmakermate/project-cart` from GitHub in the app's plugin settings, then install Project Cart.

## How it works

1. When Claude sees a shopping list in your project, it offers to build a cart. Nothing happens without a yes.
2. It reads quantities, what you already own, optional items, need-by dates and shipping notes from the conversation.
3. You review one list and change anything you like.
4. You get one link that opens your Amazon cart, plus search links for items that still need a product picked. You check out on Amazon yourself.

Project Cart never logs in to Amazon, automates a browser, places orders or asks for payment details.

## Repository layout

- `index.html`: the website (GitHub Pages)
- `.claude-plugin/marketplace.json`: the plugin marketplace
- `plugin/`: the plugin itself (`skills/project-cart/SKILL.md` and `scripts/cart_link.py`)

## Affiliate links

Affiliate tagging is switched off (`AFFILIATE_TAG = ""` in `cart_link.py`) until Amazon Associates confirms this use is allowed. When it's on, every set of links shows: "As an Amazon Associate, Project Cart earns from qualifying purchases."

## License

MIT
