import aquarium from 'libentry.so';

@Entry
@Component
struct Index {
  @State private isNight: boolean = false;
  @State private rippleVisible: boolean = false;
  @State private rippleScale: number = 0.08;
  @State private rippleAlpha: number = 0;
  @State private rippleX: number = 0;
  @State private rippleY: number = 0;
  @State private hint: string = '轻触水体 · 投喂鱼群';
  @State private pageWidth: number = 360;
  @State private pageHeight: number = 780;
  @State private wide: boolean = false;

  private rippleTimer: number = -1;
  private hintTimer: number = -1;

  private feedAt(x: number, y: number): void {
    if (this.pageWidth <= 1 || this.pageHeight <= 1) {
      return;
    }
    aquarium.feedAt(x / this.pageWidth, y / this.pageHeight);
    this.playRipple(x, y);
    this.flashHint('鱼群正在聚集');
  }

  private feedCenter(): void {
    aquarium.feedRandom();
    this.playRipple(this.pageWidth * 0.5, this.pageHeight * 0.45);
    this.flashHint('已投喂 · 鱼群正在聚集');
  }

  private toggleNight(): void {
    this.isNight = !this.isNight;
    aquarium.setNight(this.isNight);
    this.flashHint(this.isNight ? '夜色降临 · 微光浮游' : '晨光回到水族馆');
  }

  private playRipple(x: number, y: number): void {
    this.rippleVisible = true;
    this.rippleX = x;
    this.rippleY = y;
    this.rippleScale = 0.08;
    this.rippleAlpha = 0.95;
    this.getUIContext().animateTo({ duration: 1600, curve: Curve.EaseOut }, () => {
      this.rippleScale = 1;
      this.rippleAlpha = 0;
    });
    if (this.rippleTimer !== -1) {
      clearTimeout(this.rippleTimer);
    }
    this.rippleTimer = setTimeout(() => {
      this.rippleVisible = false;
    }, 1700);
  }

  private flashHint(text: string): void {
    this.hint = text;
    if (this.hintTimer !== -1) {
      clearTimeout(this.hintTimer);
    }
    this.hintTimer = setTimeout(() => {
      this.hint = '轻触水体 · 投喂鱼群';
    }, 1800);
  }

  @Builder
  private Header() {
    Row() {
      Column({ space: this.wide ? 3 : 5 }) {
        Row({ space: 7 }) {
          Circle({ width: 5, height: 5 })
            .fill('#7BF1D2')
          Text('LIVE ECOSYSTEM')
            .fontSize(this.wide ? 8 : 9)
            .fontColor('rgba(190, 240, 255, 0.56)')
            .letterSpacing(this.wide ? 1.8 : 2.2)
        }

        Text('潮汐水族馆')
          .fontSize(this.wide ? 21 : 26)
          .fontWeight(FontWeight.Medium)
          .fontColor('#F3FCFF')
          .letterSpacing(this.wide ? 2.2 : 3)
          .textShadow({ radius: 16, color: 'rgba(0, 0, 0, 0.35)', offsetX: 0, offsetY: 3 })

        Text('水草 · 珊瑚 · 共生鱼群')
          .fontSize(this.wide ? 10 : 11)
          .fontColor('rgba(190, 240, 255, 0.44)')
          .letterSpacing(this.wide ? 1.4 : 1.8)
      }
      .alignItems(HorizontalAlign.Start)

      Blank()

      Column({ space: 1 }) {
        Text('26°C')
          .fontSize(this.wide ? 12 : 13)
          .fontWeight(FontWeight.Medium)
          .fontColor('rgba(232, 252, 255, 0.92)')
          .letterSpacing(0.5)
        Text('水温')
          .fontSize(this.wide ? 7 : 8)
          .fontColor('rgba(200, 240, 255, 0.38)')
          .letterSpacing(1.5)
      }
      .padding({
        left: this.wide ? 11 : 13,
        right: this.wide ? 11 : 13,
        top: this.wide ? 7 : 9,
        bottom: this.wide ? 6 : 8
      })
      .borderRadius(15)
      .backgroundColor('rgba(5, 26, 34, 0.42)')
      .border({ width: 0.6, color: 'rgba(180, 240, 255, 0.18)' })
      .backdropBlur(14)
    }
    .width('100%')
    .alignItems(VerticalAlign.Top)
  }

  @Builder
  private Footer() {
    Column({ space: this.wide ? 8 : 10 }) {
      Row({ space: 9 }) {
        Text('＋')
          .fontSize(this.wide ? 15 : 17)
          .fontWeight(FontWeight.Lighter)
          .fontColor('#E8FBFF')
        Text('投 喂')
          .fontSize(this.wide ? 12 : 13)
          .letterSpacing(this.wide ? 2 : 2.5)
          .fontColor('#E8FBFF')
      }
      .justifyContent(FlexAlign.Center)
      .width('100%')
      .height(this.wide ? 40 : 46)
      .borderRadius(this.wide ? 20 : 23)
      .backgroundColor('rgba(7, 31, 40, 0.52)')
      .border({ width: 0.8, color: 'rgba(180, 240, 255, 0.22)' })
      .backdropBlur(18)
      .onClick(() => {
        this.feedCenter();
      })

      Row({ space: 9 }) {
        Text(this.isNight ? '☀' : '☾')
          .fontSize(this.wide ? 13 : 15)
          .fontColor('#D5F4FF')
        Text(this.isNight ? '日 间' : '夜 间')
          .fontSize(this.wide ? 12 : 13)
          .letterSpacing(this.wide ? 2 : 2.5)
          .fontColor('#D5F4FF')
      }
      .justifyContent(FlexAlign.Center)
      .width('100%')
      .height(this.wide ? 40 : 46)
      .borderRadius(this.wide ? 20 : 23)
      .backgroundColor('rgba(7, 31, 40, 0.52)')
      .border({ width: 0.8, color: 'rgba(180, 240, 255, 0.22)' })
      .backdropBlur(18)
      .onClick(() => {
        this.toggleNight();
      })

      Text(this.hint)
        .fontSize(this.wide ? 9 : 10)
        .letterSpacing(this.wide ? 1.3 : 1.6)
        .fontColor('rgba(200, 240, 255, 0.38)')
        .textAlign(TextAlign.End)
        .width('100%')
    }
    .width(this.wide ? 128 : 142)
    .alignItems(HorizontalAlign.End)
  }

  build() {
    Stack({ alignContent: Alignment.Center }) {
      XComponent({
        id: 'aquarium',
        type: XComponentType.SURFACE,
        libraryname: 'entry'
      })
        .width('100%')
        .height('100%')

      Stack({ alignContent: Alignment.TopStart }) {
        if (this.rippleVisible) {
          Stack({ alignContent: Alignment.Center }) {
            Circle()
              .width(220)
              .height(220)
              .fill(Color.Transparent)
              .stroke('rgba(180, 248, 255, 0.72)')
              .strokeWidth(1.8)
            Circle()
              .width(128)
              .height(128)
              .fill(Color.Transparent)
              .stroke('rgba(150, 235, 255, 0.30)')
              .strokeWidth(1.0)
            Circle()
              .width(66)
              .height(66)
              .fill('rgba(190, 250, 255, 0.22)')
          }
          .width(240)
          .height(240)
          .position({ x: this.rippleX - 120, y: this.rippleY - 120 })
          .scale({ x: this.rippleScale, y: this.rippleScale })
          .opacity(this.rippleAlpha)
          .hitTestBehavior(HitTestMode.None)
        }
      }
      .width('100%')
      .height('100%')
      .hitTestBehavior(HitTestMode.None)

      Column() {
        Column()
          .width('100%')
          .height(this.wide ? 116 : 190)
          .linearGradient({
            angle: 180,
            colors: [['rgba(2, 13, 19, 0.62)', 0.0], ['rgba(2, 13, 19, 0.0)', 1.0]]
          })

        Blank()

        Column()
          .width('100%')
          .height(this.wide ? 132 : 220)
          .linearGradient({
            angle: 180,
            colors: [['rgba(2, 13, 19, 0.0)', 0.0], ['rgba(2, 13, 19, 0.72)', 1.0]]
          })
      }
      .width('100%')
      .height('100%')
      .hitTestBehavior(HitTestMode.None)

      Column() {
        this.Header()

        Blank()

        this.Footer()
      }
      .width('100%')
      .height('100%')
      .alignItems(HorizontalAlign.End)
      .padding({
        top: this.wide ? 16 : 58,
        bottom: this.wide ? 12 : 32,
        left: this.wide ? 26 : 24,
        right: this.wide ? 26 : 24
      })
      .hitTestBehavior(HitTestMode.None)
    }
    .width('100%')
    .height('100%')
    .backgroundColor('#03141b')
    .onTouch((event: TouchEvent) => {
      if (event.type !== TouchType.Down) {
        return;
      }
      const t = event.touches[0];
      if (t === undefined) {
        return;
      }
      // Leave the top/bottom HUD bands and the bottom-right button column alone.
      if (t.y < (this.wide ? 64 : 160) || t.y > this.pageHeight - (this.wide ? 66 : 180)) {
        return;
      }
      if (t.x > this.pageWidth - (this.wide ? 170 : 190) &&
          t.y > this.pageHeight - (this.wide ? 140 : 230)) {
        return;
      }
      this.feedAt(t.x, t.y);
    })
    .onAreaChange((oldArea: Area, newArea: Area) => {
      this.pageWidth = Number(newArea.width);
      this.pageHeight = Number(newArea.height);
      this.wide = this.pageWidth > this.pageHeight;
    })
  }
}


