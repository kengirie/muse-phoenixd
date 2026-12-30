# muse-phoenixd

[English](README.md) | 日本語

MetaのAIエージェント、MuseのVM（Museに付いている小さなコンピュータ）で、ビットコインのLightningノードを動かすためのプログラムです。
Lightningは、ビットコインを少額でも速く送れる仕組みです。参加するコンピュータをノードと呼びます。

ノードには、ACINQという会社が出している[phoenixd](https://github.com/ACINQ/phoenixd)を使います。

MuseのVMから外へ出るには、プロキシという中継用のサーバーを通る必要があります。
phoenixdにはプロキシを使う設定がないので、そのまま起動してもACINQのノードにつながりません。
このリポジトリの`connect_shim.c`を一緒に動かすと、プロキシを経由してつながります。

> [!WARNING]
> 実験用です。mainnetでは本物のお金が動きます。なくしても困らない額で試してください。
> 少額を受け取ると、全額が手数料の前払いになり、戻ってこないことがあります。先に「[受け取る前に手数料を確かめる](#受け取る前に手数料を確かめる)」を読んでください。

## 使い方

gccとpython3が必要です。環境変数の`https_proxy`に、プロキシの住所が入っていることも確かめてください。MuseのVMでは最初から入っています。

### 1. phoenixdを用意する

[ACINQの配布ページ](https://github.com/ACINQ/phoenixd/releases)からLinux版をダウンロードします。
中に入っている`phoenixd`と`phoenix-cli`を、このフォルダに置きます。

### 2. ビルドする

```sh
gcc -shared -fPIC -o connect_shim.so connect_shim.c -ldl
```

### 3. 起動する

```sh
./run.sh mainnet
```

`mainnet`を付けないと、testnet（本物のお金を使わない練習用のネットワーク）で起動します。

初回は、シードと手数料についての確認が出ます。読んだうえで`I understand`と入力してください。確認は2回あります。

`[shim] CONNECT ... ok`と表示されたら、プロキシ経由の接続に成功しています。

### 4. 残高を見る、請求書を作る

別の画面で、同じフォルダから実行します。

```sh
export HOME="$PWD/home-mainnet"
./phoenix-cli getbalance
./phoenix-cli createinvoice --amountSat 30000 --desc "test"
```

`getbalance`の結果は、次のように読みます。

| 項目 | 意味 |
|---|---|
| `balanceSat` | 使える残高 |
| `feeCreditSat` | 手数料の前払い。残高としては使えず、返金もされない |

## 受け取る前に手数料を確かめる

Lightningで受け取るには、相手との間にチャネルという通り道が必要です。
phoenixdは、最初の受け取りのときに200万 sat分のチャネルを自動で開きます。satはビットコインの小さな単位で、1億satが1BTCです。

手数料は、次の2つの合計です。

- **サービス料:** チャネルの大きさの1%。200万 satなら20,000 sat
- **マイニング手数料:** ビットコインの取引を記録してもらうための手数料。そのときの混み具合で変わる

今の金額は、このコマンドで見積もれます。`miningFeeSat`と`serviceFeeSat`を足した額が手数料です。

```sh
./phoenix-cli estimateliquidityfees --amountSat 2000000
```

受け取った額が手数料に足りないと、チャネルは開きません。全額が手数料の前払い（`feeCreditSat`）に回ります。
前払いは、次にチャネルを開くときの手数料に使われます。

実際に、手数料が約21,461 satのときに5,000 satを受け取ったところ、残高は0 satのままでした。
くわしくは[ACINQの説明](https://phoenix.acinq.co/server/auto-liquidity)を見てください。

## しくみ

![VMの中の自作のconnect()がMetaのプロキシにつなぎ、プロキシがACINQのノードまで中継している図](docs/proxy-after.ja.svg)

ソフトは外につなぐとき、`connect()`という関数を呼びます。
Linuxには、ソフトの起動時に関数を差し替えられる機能（LD_PRELOAD）があります。これを使って`connect()`を自作のものに差し替えるので、phoenixd本体は改造しません。

1. phoenixdが、ACINQのノードにつなごうとして`connect()`を呼ぶ
2. 自作の`connect()`が、ACINQのノードではなくプロキシにつなぐ
3. プロキシに、HTTP CONNECTという決まった手順で「ACINQのノードの9735番へつないでください」と頼み、中継してもらう
4. 中継が始まったら、その接続をphoenixdに渡す

通信はphoenixdと相手の間で暗号化されているので、プロキシに中身は読めません。

### 差し替えの対象

次のポート（接続口の番号）への接続だけを、プロキシ経由にします。ほかの通信には触りません。

| ポート | 用途 |
|---|---|
| 9735 | Lightning |
| 51002、993 | Electrum（ビットコインの取引の記録を調べるためのサーバー） |

mainnetのElectrumサーバーには、50002番を使うものが多くあります。これは対象に入っていません。
対象を増やすときは、`connect_shim.c`の`is_target_port()`に番号を足して、ビルドし直してください。

### 接続先の名前を覚えておく理由

MuseのVMで相手のIPアドレス（ネット上の住所にあたる番号）を調べると、仮の番号が返ってきます。
仮の番号をプロキシに伝えても、つないでもらえません。
そこで、調べたときの名前を覚えておき、プロキシには名前で頼みます。

### 使えなかった方法

OSの設定（iptables）で通信をプロキシに回す方法も試しました。VMの権限が足りず、使えませんでした。

## シードの扱い

シードは、ウォレットの秘密の鍵にあたる12個の単語です。`home-mainnet/.phoenix/seed.dat`に保存されます。

- なくすとお金を取り出せなくなります。VMの外にも控えを取ってください。
- 人に見せたり、GitHubに上げたりしないでください。`home-`で始まるフォルダは`.gitignore`で除いてあります。
- 同じシードを、ほかのphoenixdやスマホ版のPhoenixで使わないでください。チャネルが強制的に閉じられることがあります。

## ファイル

| ファイル | 内容 |
|---|---|
| `connect_shim.c` | `connect()`を差し替えるプログラム |
| `run.sh` | `https_proxy`からプロキシの場所を読み取り、差し替えを有効にしてphoenixdを起動する |
| `docs/proxy-after.svg`、`docs/proxy-after.ja.svg` | しくみの図（英語、日本語） |

## ライセンス

[MIT](LICENSE)
