// 互換性のための定数定義 (Arduino環境に不足している分を追加)
#ifndef GPIO_CNF_OUT_PP_AF
#define GPIO_CNF_OUT_PP_AF 0x08
#endif
#ifndef TIM_OC4M_2
#define TIM_OC4M_2         0x4000
#endif
#ifndef TIM_OC4M_1
#define TIM_OC4M_1         0x2000
#endif
#ifndef TIM_OC3M_2
#define TIM_OC3M_2         0x0040
#endif
#ifndef TIM_OC3M_1
#define TIM_OC3M_1         0x0020
#endif

// 実際の配線に合わせて変更してください (12鍵盤分: ド〜シ)
// PC0はブザー、その他実在するピンを鍵盤に割り当て
const uint8_t touchPins[12] = {PC1, PC2, PC3, PC4, PC5, PC6, PC7, PD2, PD3, PD6, PD4, PD0};
const uint8_t buzzerPin = PC0;  

const uint16_t MAX_COUNT = 5000; 

const uint8_t SAMPLE_SIZE = 15;
uint16_t samples[12][SAMPLE_SIZE]; // 各ピンごとにサンプリングデータを保持 (RAM節約のためuint16_t)
uint8_t sampleIndex = 0;
int8_t activeNoteIndex = -1; // 現在鳴らしている音のインデックス (-1は無音)

// 閾値も整数で保持
const uint16_t THRESHOLD = 8; 

// ド, ド#, レ, レ#, ミ, ファ, ファ#, ソ, ソ#, ラ, ラ#, シ (A=440Hz 平均律, 周波数 x 100)
const uint32_t scaleFreqX100[12] = {26163, 27718, 29366, 31113, 32963, 34923, 36999, 39200, 41530, 44000, 46616, 49388};

// 起動時設定用変数 (デフォルト: 標準オクターブ 0, Duty比 50%, ポルタメント OFF)
int8_t octaveShift = 0;
uint8_t dutyNum = 1;
uint8_t dutyDen = 2;
bool portamentoEnabled = false;
uint32_t currentFreqX100 = 0;
const int32_t PORTAMENTO_DIV = 6; // 小さいほど速く目標音程に到達 (1/6 ≒ 16.7%ずつ接近)

// タイマー1の初期化 (PC0をPWM出力として使用)
void initTimer1PWM() {
  // GPIOC, TIM1, AFIOのクロックを有効化
  RCC->APB2PCENR |= RCC_APB2Periph_GPIOC | RCC_APB2Periph_TIM1 | RCC_APB2Periph_AFIO;
   
  // TIM1のリマップ設定 (Mapping 1: CH3をPC0に割り当てる)
  // AFIO->PCFR1 の 7:6ビットを 01 に設定
  AFIO->PCFR1 &= ~(0x3 << 6);
  AFIO->PCFR1 |= (0x1 << 6);

  // PC0をT1CH3 (Timer1 Channel 3) として設定
  GPIOC->CFGLR &= ~(0xf << (0*4));
  GPIOC->CFGLR |= (GPIO_Speed_10MHz | GPIO_CNF_OUT_PP_AF) << (0*4);
       
  // TIM1をリセット
  RCC->APB2PRSTR |= RCC_APB2Periph_TIM1;
  RCC->APB2PRSTR &= ~RCC_APB2Periph_TIM1;
   
  // プリスケーラ設定 (48MHz / 512 = 93750Hz)
  TIM1->PSC = 0x0200;
   
  // 自動リロード値 (周期) の初期設定
  TIM1->ATRLR = 1023;
   
  // 設定を即時反映
  TIM1->SWEVGR |= TIM_UG;
   
  // チャンネル3の出力を有効化 (正論理)
  TIM1->CCER |= TIM_CC3E | TIM_CC3P;
   
  // チャンネル3をPWMモード1に設定 (OC3M = 110)
  // CHCTLR2の4-6ビットがCH3のモード設定
  TIM1->CHCTLR2 |= TIM_OC3M_2 | TIM_OC3M_1;
   
  // 比較一致値 (デューティ比) を初期状態0に設定
  TIM1->CH3CVR = 0;
   
  // メイン出力有効化
  TIM1->BDTR |= TIM_MOE;
   
  // タイマー有効化
  TIM1->CTLR1 |= TIM_CEN;
}

// 周波数を設定して音を鳴らす (freqX100: 周波数x100, resetCounter: 発音開始時のみカウンタをリセット)
void playTone(uint32_t freqX100, bool resetCounter = true) {
  if (freqX100 < 100) {
    stopTone();
    return;
  }
  // 内部クロックを実測（24MHz想定）に合わせて調整 (PSC=512 -> 513分周: 24000000 / 513 * 100 ≒ 4678363)
  uint32_t period = (4678363UL + (freqX100 / 2)) / freqX100;
  uint16_t reload = (period > 3) ? (uint16_t)(period - 1) : 2;

  uint16_t compare = (uint16_t)(((uint32_t)reload * dutyNum) / dutyDen);
  if (compare == 0) compare = 1; // 高オクターブの12.5%時でも無音にならないよう下限を1にする

  TIM1->ATRLR = reload;
  TIM1->CH3CVR = compare;
  if (resetCounter) {
    TIM1->SWEVGR |= TIM_UG; // 発音開始時は即時反映
  } else if (TIM1->CNT >= reload) {
    TIM1->CNT = 0;          // ポルタメント中の周期短縮による取りこぼし防止
  }
}

// 音を止める
void stopTone() {
  TIM1->CH3CVR = 0;
  TIM1->SWEVGR |= TIM_UG;
}

uint16_t readCapacitivePin(uint8_t pin);

// 起動時の押下キーをスキャンしてオクターブ・Duty比・ポルタメントを設定
void applyStartupConfig() {
  for (uint8_t i = 0; i < SAMPLE_SIZE; i++) {
    for (uint8_t p = 0; p < 12; p++) {
      samples[p][i] = readCapacitivePin(touchPins[p]);
    }
    delay(1);
  }

  for (uint8_t p = 0; p < 12; p++) {
    uint32_t sum = 0;
    for (uint8_t i = 0; i < SAMPLE_SIZE; i++) {
      sum += samples[p][i];
    }
    uint16_t average = (uint16_t)(sum / SAMPLE_SIZE);

    if (average > THRESHOLD) {
      switch (p) {
        // 白鍵7個: オクターブ設定
        case 0:  octaveShift = -3; break; // ド (-3 oct)
        case 2:  octaveShift = -2; break; // レ (-2 oct)
        case 4:  octaveShift = -1; break; // ミ (-1 oct)
        case 5:  octaveShift =  0; break; // ファ (0 oct: 標準)
        case 7:  octaveShift =  1; break; // ソ (+1 oct)
        case 9:  octaveShift =  2; break; // ラ (+2 oct)
        case 11: octaveShift =  3; break; // シ (+3 oct)

        // 黒鍵4個: ファミコンと同じPWM Duty比設定
        case 1: dutyNum = 1; dutyDen = 8; break; // ド# (12.5%)
        case 3: dutyNum = 1; dutyDen = 4; break; // レ# (25%)
        case 6: dutyNum = 1; dutyDen = 2; break; // ファ# (50%: 標準)
        case 8: dutyNum = 3; dutyDen = 4; break; // ソ# (75%)

        // 余りの黒鍵1個: ポルタメントモード
        case 10: portamentoEnabled = true; break; // ラ# (ポルタメント ON)
      }
    }
  }
}

void setup() {
  Serial.begin(115200);
  
  // タイマーの初期化
  initTimer1PWM();
  
  // 起動時のキー状態を読み取り設定を反映
  applyStartupConfig();
  
  Serial.print("Start 12-Key Piano | Oct ");
  Serial.print(octaveShift);
  Serial.print(" | Duty ");
  Serial.print(dutyNum);
  Serial.print("/");
  Serial.print(dutyDen);
  Serial.print(" | Portamento ");
  Serial.println(portamentoEnabled ? "ON" : "OFF");
}

uint16_t readCapacitivePin(uint8_t pin) {
  pinMode(pin, OUTPUT);
  digitalWrite(pin, LOW);
  delayMicroseconds(50); 
  digitalWrite(pin, HIGH);
  delayMicroseconds(10); 
  
  // ★ 修正箇所：内部プルダウンをやめて、外部の抵抗(1.02MΩ)に任せる
  pinMode(pin, INPUT); 

  uint16_t cycles = 0;
  while (digitalRead(pin) == HIGH && cycles < MAX_COUNT) {
    cycles++;
  }
  return cycles;
}

void loop() {
  int8_t detectedNoteIndex = -1;

  // すべてのピンをスキャン
  for (uint8_t p = 0; p < 12; p++) {
    uint16_t rawValue = readCapacitivePin(touchPins[p]);
    samples[p][sampleIndex] = rawValue;

    uint32_t sum = 0;
    for (uint8_t i = 0; i < SAMPLE_SIZE; i++) {
      sum += samples[p][i];
    }
    uint16_t average = (uint16_t)(sum / SAMPLE_SIZE);

    // 各鍵盤の平均値をシリアル出力 (カンマ区切り)
    Serial.print(average);
    if (p < 11) Serial.print(",");
    else Serial.println();

    // 閾値を超えたピンを記録 (複数ある場合は最後のピン = 高い音が優先される)
    if (average > THRESHOLD) {
      detectedNoteIndex = p;
    }
  }
  
  sampleIndex = (sampleIndex + 1) % SAMPLE_SIZE;

  // 発音制御
  if (detectedNoteIndex != -1) {
    uint32_t targetFreqX100 = (octaveShift >= 0)
      ? (scaleFreqX100[detectedNoteIndex] << octaveShift)
      : (scaleFreqX100[detectedNoteIndex] >> (-octaveShift));

    if (activeNoteIndex == -1) {
      // 無音状態からの発音開始
      currentFreqX100 = targetFreqX100;
      playTone(currentFreqX100, true);
      activeNoteIndex = detectedNoteIndex;
      Serial.print("ON:");
      Serial.println(activeNoteIndex);
    } else if (portamentoEnabled) {
      // ポルタメント有効時: 目標周波数へ滑らかに近づける
      if (activeNoteIndex != detectedNoteIndex) {
        activeNoteIndex = detectedNoteIndex;
        Serial.print("ON:");
        Serial.println(activeNoteIndex);
      }
      if (currentFreqX100 != targetFreqX100) {
        int32_t diff = (int32_t)targetFreqX100 - (int32_t)currentFreqX100;
        int32_t step = diff / PORTAMENTO_DIV;
        if (step == 0) {
          currentFreqX100 = targetFreqX100;
        } else {
          currentFreqX100 = (uint32_t)((int32_t)currentFreqX100 + step);
        }
        playTone(currentFreqX100, false);
      }
    } else if (activeNoteIndex != detectedNoteIndex) {
      // 通常モード: 別の鍵盤に移ったら即座に音程を切り替え
      currentFreqX100 = targetFreqX100;
      playTone(currentFreqX100, true);
      activeNoteIndex = detectedNoteIndex;
      Serial.print("ON:");
      Serial.println(activeNoteIndex);
    }
  } else {
    if (activeNoteIndex != -1) {
      stopTone();
      activeNoteIndex = -1;
      currentFreqX100 = 0;
      Serial.println("OFF");
    }
  }

  // ループごとの微小待機はスキャン数に合わせて調整
  delay(1); 
}