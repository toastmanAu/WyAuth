# CKB On-Chain Backend

Full decentralization — no trusted servers. The credential lives in a CKB cell.

## How it works

```
Device generates session ID
    │
    ▼
Device displays QR → app.joyid.dev/auth?...&redirectURL=https://wyauth-page.pages.dev?session=<id>
    │
    ▼
User authenticates on phone
JoyID redirects to static page (hosted on Cloudflare Pages / IPFS)
    │
    ▼
Static page writes credential to CKB cell:
  - lock script args = keccak256(session_id)  ← only device knows session_id
  - output data = JSON credential (encrypted with session_id as key)
  - capacity = 200 CKB (refundable)
    │
    ▼
Device polls CKB Indexer API:
  GET /cells?lock_script_args=<keccak256(session_id)>
    │
    ▼
Cell found → device decrypts data → verifies P-256 sig
    │
    ▼
Device destroys cell (reclaims CKB, tx fee ~0.001 CKB)
```

## Why this works

CKB's cell model is perfect for this:
- Cells are arbitrary data blobs with arbitrary lock scripts
- The lock script can be set such that ONLY the device's private key (or the session holder) can consume it
- The static callback page doesn't need server infrastructure — just a browser running CCC SDK
- Total cost: ~0.001 CKB in tx fees (cell created + cell destroyed), capacity is fully refunded

## Implementation status

Planned for WyAuth v1.1. The static callback page needs:
- `@ckb-ccc/connector-react` or vanilla CCC to write the cell
- The device needs a funded CKB address to create the cell (can use WyVault's own address)

## Alternative: Light client

Instead of polling a public indexer, the device can run a CKB light client (we already have one at 192.168.68.91:9001) and watch for the specific lock script directly. True peer-to-peer, zero external dependencies.
