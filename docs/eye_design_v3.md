保留奶油白底、75×75 极简实体色块与轻微光晕，不引入写实细节。形状简称：`超`(SQUIRCLE)、`圆`(CIRCLE)、`^`(CHEVRON_UP)、`v`(CHEVRON_DOWN)、`线`(LINE)、`x`(CROSS)、`>`(VEE_R)、`<`(VEE_L)、`|`(BAR_V)、`心`(HEART)。下表仅列非默认关键参数（默认 `lid/tilt/bend/ty/rot=0, sx/sy/glow/lite=100`），时长为 `进/持/出(ms)`。

### 一、30 表情参数与动效规格（0–19 保序，20–29 末尾追加）

| # | Expr（情绪） | 形 | 关键参数（L/R 非对称单列） | 时长 | 核心动效与曲线 |
|---|---|---|---|---|---|
| 0 | neutral 平静 | 超 | 默认 | 180/∞/180 | 4s 慢呼吸(sy±3)、3-6s 偶发眨眼，Sine |
| 1 | happy 开心 | ^ | sy96 glow115 | 140/2500/180 | 上提轻弹(ty-2)，OutBack |
| 2 | angry 生气 | 超 | lid_t26 tilt_t18 sx106 sy94 rot14 | 120/2500/200 | 急促挤压+低频微颤(±1px)，OutExpo |
| 3 | sad 难过 | 超 | lid_t16 tilt_t-16 sx96 sy88 ty4 rot-12 lite92 | 260/3000/240 | 缓慢下沉、6s 长呼吸，InOutSine |
| 4 | surprised 惊讶 | 圆 | sx118 sy118 glow125 lite106 | 90/1600/200 | 1.24x 过冲回弹后定格，OutBack |
| 5 | scared 害怕 | 圆 | lid_t6 lid_b12 bend_b-6 sx114 sy104 ty-2 glow120 | 110/2200/200 | 4Hz 微颤+小幅回缩，Linear 抖动 |
| 6 | sleepy 困倦 | 线 | ty4 lite82 | 350/∞/280 | 5s 慢沉呼吸(ty+2)，InOutSine |
| 7 | bored 无聊 | 超 | lid_t54 bend_t6 lid_b10 ty2 glow70 lite76 | 280/∞/220 | 极慢水平扫视(±6px)，InOutQuad |
| 8 | confused 困惑 | 超 | L:lid_t22 tilt_t-10 ty-3 / R:sx94 ty3 | 180/2400/180 | 轻微歪头(rot±4)+单眼微眨，OutCubic |
| 9 | thinking 思考 | 超 | lid_t34 bend_t12 ty-4 glow95 | 180/∞/160 | 连眨 2 次+斜上慢扫，InOutCubic |
| 10 | love 喜爱 | 心 | sx104 sy104 glow128 lite105 | 160/2600/200 | 1.2Hz 双拍心跳缩放(±6%)，OutBack |
| 11 | wink 眨眼 | 超+线 | L:超 glow106 / R:线 ty6 | 100/900/140 | 右眼速闭微弹、左眼轻抬，OutBack |
| 12 | dizzy 眩晕 | x | sx90 sy90 glow105 lite88 | 140/2500/220 | 连续小幅绕圈+rot 摆动，Sine |
| 13 | dead 宕机 | x | sx98 sy98 glow65 lite55 | 120/∞/300 | 急停熄晕、零呼吸、禁眨眼，Step |
| 14 | curious 好奇 | 超 | L:sx108 sy108 ty-2 glow112 / R:lid_t10 sx94 ty3 | 150/2400/180 | 歪头+探头前倾缩放，OutBack |
| 15 | suspicious 怀疑 | 超 | lid_t44 bend_t-8 lid_b14 ty-3 glow85 lite88 | 200/2600/180 | 慢速左右斜视扫视，InOutQuad |
| 16 | excited 兴奋 | ^ | sx112 sy112 ty-4 glow135 lite108 | 100/2200/160 | 3Hz 连续弹性跳动(ty-5)，OutBack |
| 17 | listen 聆听 | 超 | sx102 sy108 glow112 lite106 | 140/∞/160 | 歪头 15°+音量包络驱动 sy，OutCubic |
| 18 | shake 摇晃 | >+< | L:> / R:< sx106 sy106 glow122 | 80/1200/180 | 高频挤压回弹(±4px)，OutExpo |
| 19 | snap 响指 | \|+< | L:\| / R:< sx104 glow116 | 80/4000/180 | 瞬亮闪晕(glow→130 回落)，OutBack |
| 20 | smug 得意 | 超 | lid_t42 bend_t-10 lid_b18 sx104 glow112 | 180/2400/180 | 缓抬下巴(ty-3)+微晃，InOutCubic |
| 21 | proud 自豪 | ^ | sx106 sy84 ty-6 glow122 | 160/2400/200 | 昂首慢升+轻呼吸，OutCubic |
| 22 | shy 害羞 | 超 | lid_b28 bend_b14 sx92 sy86 ty6 glow118 | 200/2400/200 | 视线斜下回避+轻微左右扭动，InOutSine |
| 23 | cry 委屈哭 | v | sy90 ty5 glow105 lite94 | 150/2500/220 | 5Hz 抽泣微颤+下垂，Sine |
| 24 | relieved 松口气 | 线 | bend_t-12 sx104 ty3 glow108 | 240/2200/220 | 1.5s 慢呼气下沉(ty+3)，OutSine |
| 25 | panic 慌乱 | 圆 | L:sx118 sy118 / R:sx94 sy94 glow125 | 80/2000/180 | 8Hz 水平急抖+左右眼大小交替，Linear |
| 26 | yawn 打哈欠 | 超 | lid_t32 lid_b24 sx86 sy116 ty2 lite88 | 320/1800/300 | 先纵向拉长再收成线态回弹，InOutSine |
| 27 | smirk 坏笑 | 超 | L:lid_t48 tilt_t12 / R:lid_t16 sx106 rot-6 | 150/2200/180 | 单侧挑眉微扬+轻斜视，OutBack |
| 28 | pleading 恳求 | 圆 | lid_t18 tilt_t-14 lid_b12 sx110 sy112 ty2 glow126 | 180/2600/200 | 水润放大+轻仰视+慢眨，InOutSine |
| 29 | focus 专注 | 超 | lid_t28 lid_b20 sx106 sy82 glow115 lite106 | 120/∞/160 | 锁定归中、零游走、极短眨眼，OutExpo |

### 二、视觉区分原则（防撞型）
- **开心系**：`happy` 标准 `^` 舒展；`excited` 放大上提+3Hz 弹跳；`proud` 压扁高抬(ty-6)；`love` 独占 `心` 形双拍跳动，绝不再借用 `<`。
- **低落系**：`sad` 保持 `超` 外垂静默；`cry` 用 `v` 紧闭抽泣；`pleading` 用大 `圆`+内挑上睑保留无辜感。
- **惊恐/失效系**：`surprised` 对称定格大圆；`scared` 下睑上顶轻抖；`panic` 大小眼+8Hz 狂扫；`dizzy` 旋转高亮 `x`，`dead` 静止低亮 `x`。
- **狡黠系**：`smug` 对称半眯上扬，`smirk` 强非对称单侧挑眉。

### 三、状态机叠加与过渡规则
- **叠加**：`ST_IDLE` 叠加 `lid_t+14`/慢游走/低频呼吸；`ST_ARMED` 强制归中+弹簧回弹；`ST_LISTEN` 叠加 15° 歪头与振幅 `sy` 脉动（覆盖 `ty` 游走）；`ST_THINK` 叠加双连眨与水平扫视；`ST_SPEAK` 强制正对归中+随打字触发轻量微颤。情绪优先级：`shake/snap` > 显式 `set_expr` > 状态默认姿态。
- **过渡**：最短过渡 `>=90ms`，严禁参数瞬移；跨形状切换（如 `超→心/x/^`）在 **50% 进度点** 配合一次 70ms 极速挤压眨眼完成换形；眨眼动画具有最高层叠优先级（`dead/shake/cry` 期间屏蔽自动眨眼）。

### 四、GIF 与实现验收序列
建议按 5 组制作 60fps 循环演示包（每组 1.8s/表情，含 150ms 眨眼过渡）：
1. **日常基态**：`neutral → blink → sleepy → yawn → relieved → bored`
2. **正向情绪**：`happy → excited → love → proud → wink → smug → smirk`
3. **负向/惊恐**：`sad → cry → pleading → angry → surprised → scared → panic`
4. **交互认知**：`curious → confused → suspicious → thinking → listen → focus → shy`
5. **物理与极端**：`shake → dizzy → dead → snap`