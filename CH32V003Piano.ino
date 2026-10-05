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
const int touchPins[12] = {PC1, PC2, PC3, PC4, PC5, PC6, PC7, PD2, PD3, PD4, PD6, PD0};
const int buzzerPin = PC0;  

const long MAX_COUNT = 5000; 

const int SAMPLE_SIZE = 15;
long samples[12][SAMPLE_SIZE]; // 各ピンごとにサンプリングデータを保持
int sampleIndex = 0;
int activeNoteIndex = -1; // 現在鳴らしている音のインデックス (-1は無音)

// 閾値も小数(float)ではなく整数(long)に変更します
const long THRESHOLD = 8; 

// ド, ド#, レ, レ#, ミ, ファ, ファ#, ソ, ソ#, ラ, ラ#, シ
const float scale[12]  = {264.252, 280.266, 296.330, 313.927, 333.728, 353.128, 372.888, 395.889, 418.110, 444.500, 471.052, 500.666};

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

// 周波数を設定して音を鳴らす
void playTone(float frequency) {
  if (frequency < 1.0) {
    stopTone();
    return;
  }
  // 内部クロックを実測（24MHz想定）に合わせて調整 (46875 = 24000000 / 512)
  uint16_t reload = (uint16_t)(46875.0 / frequency);
  TIM1->ATRLR = reload;
  TIM1->CH3CVR = reload / 2; // デューティ比50%
  TIM1->SWEVGR |= TIM_UG;    // 設定を更新
}

// 音を止める
void stopTone() {
  TIM1->CH3CVR = 0;
  TIM1->SWEVGR |= TIM_UG;
}

void setup() {
  Serial.begin(115200);
  
  // タイマーの初期化
  initTimer1PWM();
  
  // サンプルの初期化
  for (int p = 0; p < 12; p++) {
    for (int i = 0; i < SAMPLE_SIZE; i++) {
      samples[p][i] = 0;
    }
  }
  
  Serial.println("Start 12-Key Piano");
}

long readCapacitivePin(int pin) {
  pinMode(pin, OUTPUT);
  digitalWrite(pin, LOW);
  delayMicroseconds(50); 
  digitalWrite(pin, HIGH);
  delayMicroseconds(10); 
  
  // ★ 修正箇所：内部プルダウンをやめて、外部の抵抗(1.02MΩ)に任せる
  pinMode(pin, INPUT); 

  long cycles = 0;
  while (digitalRead(pin) == HIGH && cycles < MAX_COUNT) {
    cycles++;
  }
  return cycles;
}

void loop() {
  int detectedNoteIndex = -1;

  // すべてのピンをスキャン
  for (int p = 0; p < 12; p++) {
    long rawValue = readCapacitivePin(touchPins[p]);
    samples[p][sampleIndex] = rawValue;

    long sum = 0;
    for (int i = 0; i < SAMPLE_SIZE; i++) {
      sum += samples[p][i];
    }
    long average = sum / SAMPLE_SIZE;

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
    if (activeNoteIndex != detectedNoteIndex) {
      playTone(scale[detectedNoteIndex]);
      activeNoteIndex = detectedNoteIndex;
      Serial.print("ON:");
      Serial.println(activeNoteIndex);
    }
  } else {
    if (activeNoteIndex != -1) {
      stopTone();
      activeNoteIndex = -1;
      Serial.println("OFF");
    }
  }

  // ループごとの微小待機はスキャン数に合わせて調整
  delay(1); 
}