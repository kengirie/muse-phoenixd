# MuseのVMでLightningノードを動かす

MuseのVMで、ACINQのphoenixdを動かしてみました。

## 止まったところ

VMの外向き通信はプロキシを通ります。phoenixdにはプロキシ設定がありません。
そのまま起動すると、ACINQのノードへの接続が途中で切れました。Electrumへの接続も同じです。

iptablesで接続を横取りする方法も試しました。VMでは権限がなく、使えませんでした。

## 通した方法

`connect()`を差し替える小さなライブラリを書きました（`connect_shim.c`）。
LightningとElectrumのポートへの接続だけ、プロキシにCONNECTを頼んでトンネルにします。
ほかの接続には触りません。

DNSが返す仮のIPではCONNECTできないので、ホスト名も記録して、名前でCONNECTします。

暗号化はトンネルの中です。LightningのNoiseもElectrumのTLSも、そのまま相手とつながります。

## 結果

testnetでACINQのノードに接続できました。Electrumもつながり、ブロック高が進むのを確認しました。

mainnetでも接続できました。5,000 satのインボイスを払ってもらいましたが、チャネルは開きませんでした。
自動で開くチャネルが2,000,000 sat分で、手数料が約21,461 satだったためです。
5,000 satは手数料の前払い残高になりました。返金はされません。

金額の見積もりを読み違えたのが原因です。少額で試すときは手数料を先に確かめてください。

## 使い方

phoenixd本体は[ACINQ公式](https://github.com/ACINQ/phoenixd/releases)から入れてください。

```sh
gcc -shared -fPIC -o connect_shim.so connect_shim.c -ldl
./run.sh testnet
```

`run.sh`は`https_proxy`からプロキシの場所を読みます。シードは`home-<chain>/`の下にできます。
シードと残高の扱いは自己責任でお願いします。
