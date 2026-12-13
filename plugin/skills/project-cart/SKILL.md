---
name: project-cart
description: Use whenever you read, review, check, edit, write or finish a parts list, bill of materials, shopping list, supply list or packing list (a table of parts, quantities, a "buy" or "have" column, Amazon search links), even if the user only asked you to check or improve the list, and when the user asks to buy, order or add items to their Amazon cart. Ends that work by offering to put the items in an Amazon cart for review, and builds the cart link.
---

# Project Cart

Turn the things a project needs into one Amazon cart the user reviews and checks out themselves.

You never log in to Amazon, drive a browser on Amazon, place orders, or ask for payment details. The user always finishes on Amazon's own cart page.

## 1. Offer, don't assume

When you've read, checked, or changed a shopping or parts list, finish your answer to what the user asked, then end that same reply with one line offering the cart, naming the project and the item count:

> "Want me to put the 10 items for the Webshooter build into an Amazon cart for you to review?"

Wait for a yes. If the user says no, don't offer again in this conversation unless they ask.

If the user already asked you to order, buy, or make a cart, that request is the yes: skip the offer and go straight to the review list. Never skip the review list itself.

## 2. Gather context from what the user already gave you

Read the conversation and any project files. Pull out:

- **Items:** name, the spec or search phrase, and the quantity to buy. If a list has both a per-unit count and a total to buy, use the total.
- **Already owned:** ticked "have" boxes, "from stock", "already have". Leave those out and say so.
- **Optional items:** marked optional, fallback, backup. Ask before including them.
- **Need-by date:** an event, gift, or build date. Work out the latest sensible order date.
- **Shipping notes:** Prime or fast shipping, avoid overseas sellers, items known to ship slowly (for example lithium batteries), a surprise gift that shouldn't arrive where the recipient will see it.
- **Ship-to:** if the user mentions where it should go, remind them to pick that address at checkout. Never ask them to type an address, and never store one.

- **Pieces vs packs:** quantities in a parts list are usually pieces. Small parts (switches, buttons, modules, screws) mostly sell in multipacks, so tell the user one pack may cover several pieces, and keep the cart quantity at 1 pack unless they pick a single-unit listing.

Don't invent constraints. If the need-by date isn't clear and it matters, ask one short question.

## 3. Show one review list

Show a compact table: item, what to look for, qty, and a note column for flags (optional, ships slowly, check the arrival date). Below it, list anything you skipped and why.

Don't show prices or delivery dates you haven't read from Amazon. Prices from memory are often wrong, and Amazon's rules don't allow them. Say that the user will see current prices and delivery dates in the cart.

Ask: "Anything to drop, swap, or change before I make the links?" Put any question about optional items in this same message. Then stop and wait for the user's answer. Don't make links in the same turn as the review list, even if the list looks final. Apply their edits, then go to step 4.

## 4. Make the links

If you can run code, write the reviewed list to a JSON file and run:

```
python3 ${CLAUDE_PLUGIN_ROOT}/skills/project-cart/scripts/cart_link.py items.json
```

The file can be a plain list of items or `{"items": [...]}`. Each item has `name` and `qty`, plus either `asin` (a 10-character Amazon product ID, or an Amazon product URL the user gave) or `search` (the phrase to search for). Only use an ASIN that came from the user, the project, or an Amazon page you actually read. Never guess one.

If you can't run code, build the links yourself:

- One cart link for all items with an ASIN:
  `https://www.amazon.com/gp/aws/cart/add.html?ASIN.1=<ASIN>&Quantity.1=<qty>&ASIN.2=<ASIN>&Quantity.2=<qty>`
- A search link for each item without one:
  `https://www.amazon.com/s?k=<search phrase, URL-encoded>`

Don't add any affiliate tag yourself. Only use links exactly as the script returns them.

## 5. Hand off

- If there's a cart link, give it first as **Review your cart on Amazon** and say what's in it.
- Then list the search links: "Pick a product for each of these, then add it to the same cart."
- Repeat the timing flags: what to order first and the date things need to arrive by.
- If the script's output has a `disclosure`, show it word for word under the links, every time you show links.
- Remind the user to choose the shipping address and delivery speed on Amazon before checking out.

## Example

Input: a project parts table with "Have?", "Per unit", and "Buy" columns, a note to order by Sunday for a Tuesday arrival, and a note that batteries can ship slowly.

Good review list: 10 items to buy using the Buy column; screws, wire, and filament skipped as "from stock"; one-way bearings marked optional with a question; batteries flagged "order first"; a closing line saying everything needs to arrive by Tuesday.
