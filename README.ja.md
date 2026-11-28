# SubtleEffects for LeviMC

[English](README.md)

![SubtleEffects のアイコン](assets/icon.png)

SubtleEffects は、Minecraft 統合版にささやかな演出を足す MOD です。夜の草むらや花の上にホタルが飛び、焚き火や火から火の粉が舞い、溶岩と水が触れる場所から蒸気が上がります。ほかにも、殴られたニワトリから羽が散る、寝ているプレイヤーやモブから「Z」が浮かぶ、スライムの着地跡が残る、使った金床から火花が出る、といった演出があります。

演出はすべて自分の画面にだけ描かれます。ブロックやアイテムは追加せず、リソースパックも不要で、サーバーには何も送りません。どのワールドやサーバーでも使えます。

## 対応環境と導入

Windows x64 版 Minecraft 統合版 **1.26.60.5** と **LeviLamina Client 26.60.9** 向けです。

LeviLauncher では [SubtleEffects をインストール](levilauncher://install/github.com/sh-ayu/SubtleEffects?version=1.0.0) から導入できます。手動で入れる場合は、[Releases](https://github.com/sh-ayu/SubtleEffects/releases) から `SubtleEffects-client-windows-x64.zip` をダウンロードし、中の `SubtleEffects` フォルダーをインスタンスの `mods` フォルダーに展開してから、ゲームを起動してください。

## 演出

| 演出 | 出る条件 |
| --- | --- |
| ホタル | オーバーワールドの夜、草・シダ・花の上。雨の間は出ません。夕方から少しずつ増え、夜明け前に消えていきます。 |
| 焚き火の火の粉 | 火がついている焚き火の上。魂の焚き火からは青い火の粉が出ます。 |
| 火の火の粉 | 火と魂の火の上。 |
| 蒸気 | 溶岩と水が触れる場所と、水で溶岩や火が消えたとき。 |
| 羽 | ニワトリがダメージを受けたとき。 |
| Zzz | 寝ているプレイヤーやモブの頭上（自分は除く）。 |
| スライムの着地跡 | スライムが着地した場所。数秒で消えます。 |
| 金床の火花 | 金床を使ったときと、金床が落ちてきたとき。 |

## 設定

最初の読み込み時に `mods/SubtleEffects/config/config.json` が作られます。書き換えた内容は、再起動しなくても2秒ほどで反映されます。ModMenuBE を使っている場合は、そこからも同じ項目を変更できます。

| キー | 既定値 | 説明 |
| --- | --- | --- |
| `enabled` | `true` | すべての演出を表示します。 |
| `textures` | `true` | ドット絵のテクスチャで描きます。オフにすると単色の図形になります。 |
| `density` | `1.0` | 演出が出る頻度の倍率です（0〜4）。 |
| `maxParticles` | `600` | パーティクル全体の上限です（50〜4000）。 |
| `radius` | `14` | 周りのブロックを探す半径です（4〜32）。 |
| `fireflies` | `true` | 夜のホタル。 |
| `maxFireflies` | `45` | ホタルの上限です（0〜300）。 |
| `campfireEmbers` | `true` | 焚き火の火の粉。 |
| `fireEmbers` | `true` | 火の火の粉。 |
| `lavaSteam` | `true` | 溶岩と水が触れる場所の蒸気。 |
| `chickenFeathers` | `true` | ダメージを受けたニワトリの羽。 |
| `sleepingZzz` | `true` | 寝ている相手の Zzz。 |
| `slimeTrails` | `true` | スライムの着地跡。 |
| `anvilSparks` | `true` | 金床の火花。 |
| `debug` | `false` | 5秒ごとにパーティクル数と発生源の数をログに出します。 |

FPS が下がる場合は、`density`、`radius`、`maxParticles` を下げてください。

## ビルド

Windows x64 の開発環境で、xmake 3.x と clang-cl を使います。

```powershell
xmake f -m release -y
xmake build -y
```

MOD は `bin/SubtleEffects/` に出力されます。パーティクル計算の単体テストは、次の手順で実行できます。

```powershell
xmake f -m release -y --with_mod=false
xmake build -y subtleeffects_tests
xmake run subtleeffects_tests
```

## クレジットとライセンス

Java 版の [Subtle Effects](https://modrinth.com/mod/subtle-effects)（MincraftEinstein 作）に着想を得ています。この MOD は統合版向けにゼロから書いた非公式の実装です。元の作者とは関係がなく、承認も受けていません。元 MOD のコード・テクスチャ・音は一切使っていません。

SubtleEffects は [MIT ライセンス](LICENSE)で公開しています。リンクしているコンポーネントについては[サードパーティー表記](THIRD_PARTY_NOTICES.md)を参照してください。
