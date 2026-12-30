# muse-phoenixd

English | [日本語](README.ja.md)

Run a Bitcoin Lightning node on the VM (a small cloud computer) that comes with Muse, Meta's AI agent.
Lightning is a network for sending bitcoin quickly, even in small amounts. Each computer that takes part is called a node.

The node software is [phoenixd](https://github.com/ACINQ/phoenixd), made by ACINQ.

Traffic from the Muse VM to the internet has to go through a proxy, a server that relays connections.
phoenixd has no proxy setting, so on its own it can't reach ACINQ's node.
Running it together with `connect_shim.c` from this repository sends the connection through the proxy.

> [!WARNING]
> This is an experiment. On mainnet it moves real money, so only use an amount you can afford to lose.
> If you receive a small amount, all of it may be kept as a non-refundable prepayment for fees. Read [Check the fees before you receive](#check-the-fees-before-you-receive) first.

## Usage

You need gcc and python3. The `https_proxy` environment variable must also hold the proxy's address. On the Muse VM it is already set.

### 1. Get phoenixd

Download the Linux build from [ACINQ's releases page](https://github.com/ACINQ/phoenixd/releases).
Put the `phoenixd` and `phoenix-cli` files from it in this folder.

### 2. Build the shim

```sh
gcc -shared -fPIC -o connect_shim.so connect_shim.c -ldl
```

### 3. Start the node

```sh
./run.sh mainnet
```

Without `mainnet`, it starts on testnet, a practice network that doesn't use real money.

On the first run, phoenixd shows two notices, one about your seed and one about fees. Read each one and type `I understand`.

When you see `[shim] CONNECT ... ok`, the connection through the proxy is working.

### 4. Check the balance and create an invoice

In another terminal, run these from the same folder:

```sh
export HOME="$PWD/home-mainnet"
./phoenix-cli getbalance
./phoenix-cli createinvoice --amountSat 30000 --desc "test"
```

`getbalance` returns these fields:

| Field | Meaning |
|---|---|
| `balanceSat` | The balance you can spend |
| `feeCreditSat` | Prepaid fees. You can't spend this, and it is not refunded |

## Check the fees before you receive

To receive over Lightning, you need a channel, a payment path between your node and the other side.
On your first payment, phoenixd automatically opens a channel of 2,000,000 sat. A sat is a small unit of bitcoin: 100 million sat make 1 BTC.

The fee has two parts:

- **Service fee:** 1% of the channel size, so 20,000 sat for a 2,000,000 sat channel
- **Mining fee:** the cost of recording the transaction on the Bitcoin blockchain, which changes with how busy the network is

This command estimates the current cost. Add `miningFeeSat` and `serviceFeeSat` to get the total.

```sh
./phoenix-cli estimateliquidityfees --amountSat 2000000
```

If the payment doesn't cover the fee, the channel doesn't open, and the full amount becomes prepaid fees (`feeCreditSat`).
That credit goes toward the fee the next time a channel is opened.

In my test, I received 5,000 sat when the fee was about 21,461 sat, and the balance stayed at 0 sat.
See [ACINQ's documentation](https://phoenix.acinq.co/server/auto-liquidity) for details.

## How it works

![The custom connect() in the Muse VM connects to Meta's proxy, which relays the connection to ACINQ's node](docs/proxy-after.svg)

Programs open network connections by calling a function named `connect()`.
Linux can replace functions like this when a program starts, using a feature called LD_PRELOAD. This project uses it to swap in its own `connect()`, so phoenixd itself is not modified.

1. phoenixd calls `connect()` to reach ACINQ's node
2. The custom `connect()` connects to the proxy instead
3. It asks the proxy to relay to port 9735 on ACINQ's node, using a standard request called HTTP CONNECT
4. Once the relay is open, it returns the connection to phoenixd

The traffic is encrypted between phoenixd and the other side, so the proxy can't read it.

### Which connections are redirected

Only connections to these ports go through the shim. Everything else is left alone.

| Port | Used for |
|---|---|
| 9735 | Lightning |
| 51002, 993 | Electrum (servers used to look up Bitcoin transactions) |

Many mainnet Electrum servers use port 50002, which is not on this list.
To add a port, edit `is_target_port()` in `connect_shim.c` and build again.

### Why it remembers host names

When you look up an IP address on the Muse VM, you get a placeholder address instead of the real one.
The proxy can't connect to a placeholder address.
The shim remembers which host name each address came from and gives the proxy the name instead.

### What didn't work

I also tried redirecting traffic to the proxy with the operating system's firewall rules (iptables). The VM doesn't have the permissions for that.

## Keep your seed safe

The seed is a set of 12 words that acts as the wallet's secret key. It is stored in `home-mainnet/.phoenix/seed.dat`.

- If you lose it, you lose access to your money. Keep a copy outside the VM.
- Don't show it to anyone or upload it to GitHub. Folders starting with `home-` are excluded by `.gitignore`.
- Don't use the same seed in another phoenixd or in the Phoenix mobile app. Your channels may be force-closed.

## Files

| File | Description |
|---|---|
| `connect_shim.c` | Replaces `connect()` |
| `run.sh` | Reads the proxy's address from `https_proxy` and starts phoenixd with the shim |
| `docs/proxy-after.svg`, `docs/proxy-after.ja.svg` | The diagram, in English and Japanese |

## License

[MIT](LICENSE)
