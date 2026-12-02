/** The page's words in the app's four languages (env.locale). Add a key to all four. */
import type { MiniappEnv } from "@tikpal/miniapp";

export type Scene = "mask" | "foot" | "tea" | "nap";
export const SCENES: Scene[] = ["mask", "foot", "tea", "nap"];

type Words = {
  /** For Intl's dates and times. */
  intl: string;
  title: string;
  /** The line under the title: this week's minutes, or a nudge when there are none. */
  weekLead: (minutes: number, runs: number) => string;
  weekEmpty: string;
  /** Monday first. */
  days: string[];
  scene: Record<Scene, { name: string; what: string }>;
  times: (n: number) => string;
  duration: (minutes: number) => string;
  month: string;
  less: string;
  more: string;
  minutesUnit: string;
  share: string;
  recent: string;
  stopped: (minutes: number, planned: number) => string;
  loading: string;
  emptyTitle: string;
  emptyText: string;
  emptyTry: string[];
  recordsOff: string;
  offline: string;
  signedOut: string;
  denied: string;
  update: string;
  failed: string;
  retry: string;
  note: string;
};

/** Minutes as the language says them: 45 分钟, 1 小时 5 分钟; 45 min, 1 h 5 min. */
function dur(locale: MiniappEnv["locale"], minutes: number): string {
  const h = Math.floor(minutes / 60);
  const m = minutes % 60;
  switch (locale) {
    case "zh-Hans":
      return h ? (m ? `${h} 小时 ${m} 分钟` : `${h} 小时`) : `${m} 分钟`;
    case "ja":
      return h ? (m ? `${h}時間${m}分` : `${h}時間`) : `${m}分`;
    default:
      return h ? (m ? `${h} h ${m} min` : `${h} h`) : `${m} min`;
  }
}

const WORDS: Record<MiniappEnv["locale"], Words> = {
  "zh-Hans": {
    intl: "zh-CN",
    title: "我的此刻",
    weekLead: (m, n) => `这周留给自己 ${dur("zh-Hans", m)}，${n} 次`,
    weekEmpty: "这周还没开始。今晚，留几分钟给自己？",
    days: ["一", "二", "三", "四", "五", "六", "日"],
    scene: {
      mask: { name: "花开时光", what: "敷面膜" },
      foot: { name: "静水时光", what: "泡脚" },
      tea: { name: "一盏茶", what: "茶歇" },
      nap: { name: "云眠", what: "午休" },
    },
    times: (n) => `${n} 次`,
    duration: (m) => dur("zh-Hans", m),
    month: "近五周",
    less: "少",
    more: "多",
    minutesUnit: "分钟",
    share: "近 30 天",
    recent: "最近",
    stopped: (m, p) => `提前结束 · ${m}/${p} 分钟`,
    loading: "正在读你的记录…",
    emptyTitle: "还没有记录",
    emptyText: "在 Tikpal Voice 上打开「此刻」，做完一次，这里就有一朵花。也可以直接对伙伴说：",
    emptyTry: ["「我要敷面膜」", "「泡脚二十分钟」", "「泡杯茶，三分钟后叫我」"],
    recordsOff: "还没开始记。下次跟伙伴说话时，它会问你要不要把「此刻」记下来；答应了以后，每做完一次都会出现在这里。",
    offline: "没连上网。连上以后再试一次。",
    signedOut: "先在 Tikpal App 里登录，再打开这里。",
    denied: "Tikpal App 没让这个小程序读记录。",
    update: "更新 Tikpal App 以后就能看。",
    failed: "没读出来，再试一次。",
    retry: "再试一次",
    note: "记录来自 Tikpal Voice 上的「此刻」：只记哪天、哪个场景、几分钟、做完没有，不录音，也不记 TA 的话。",
  },
  en: {
    intl: "en",
    title: "My Moments",
    weekLead: (m, n) => `${dur("en", m)} for yourself this week, ${n} ${n === 1 ? "time" : "times"}`,
    weekEmpty: "Nothing yet this week. A few minutes for yourself tonight?",
    days: ["M", "T", "W", "T", "F", "S", "S"],
    scene: {
      mask: { name: "Self Care", what: "Face mask" },
      foot: { name: "Unwind", what: "Foot soak" },
      tea: { name: "Tea Time", what: "Tea break" },
      nap: { name: "Nap", what: "Rest" },
    },
    times: (n) => `${n} ${n === 1 ? "time" : "times"}`,
    duration: (m) => dur("en", m),
    month: "Last five weeks",
    less: "Less",
    more: "More",
    minutesUnit: "min",
    share: "Last 30 days",
    recent: "Recent",
    stopped: (m, p) => `Ended early · ${m} of ${p} min`,
    loading: "Reading your moments…",
    emptyTitle: "No moments yet",
    emptyText: "Open Moment on Tikpal Voice and finish one: a flower will appear here. Or just tell your buddy:",
    emptyTry: ["“I'm putting on a face mask”", "“Foot soak for twenty minutes”", "“Tell me when my tea is ready in three minutes”"],
    recordsOff:
      "Nothing is kept yet. Next time you talk with your buddy, it will ask whether to keep your moments; once you say yes, each one shows up here.",
    offline: "You're offline. Try again once you're connected.",
    signedOut: "Sign in to the Tikpal app first, then open this again.",
    denied: "The Tikpal app doesn't let this mini app read your records.",
    update: "Update the Tikpal app to see this.",
    failed: "Couldn't read them. Try again.",
    retry: "Try again",
    note: "These come from Moment on Tikpal Voice: only the day, the scene, the minutes and whether it finished. No recordings, nothing of their voice.",
  },
  ja: {
    intl: "ja-JP",
    title: "わたしのひととき",
    weekLead: (m, n) => `今週、自分のために ${dur("ja", m)}・${n} 回`,
    weekEmpty: "今週はまだです。今夜、少しだけ自分のために。",
    days: ["月", "火", "水", "木", "金", "土", "日"],
    scene: {
      mask: { name: "花ひらく時間", what: "フェイスマスク" },
      foot: { name: "しずかな水", what: "足湯" },
      tea: { name: "一杯のお茶", what: "ティーブレイク" },
      nap: { name: "雲のまどろみ", what: "お昼寝" },
    },
    times: (n) => `${n} 回`,
    duration: (m) => dur("ja", m),
    month: "この5週間",
    less: "少",
    more: "多",
    minutesUnit: "分",
    share: "この 30 日",
    recent: "最近",
    stopped: (m, p) => `途中で終了・${m}/${p} 分`,
    loading: "記録を読み込んでいます…",
    emptyTitle: "まだ記録がありません",
    emptyText: "Tikpal Voice で「Moment」を開いて一度終えると、ここに花がひとつ咲きます。相棒にこう話しかけても：",
    emptyTry: ["「フェイスマスクするね」", "「足湯を二十分」", "「お茶、三分後に教えて」"],
    recordsOff: "まだ記録していません。次に相棒と話すとき、記録してよいか聞かれます。はいと答えると、終えるたびにここに表示されます。",
    offline: "オフラインです。つながったらもう一度お試しください。",
    signedOut: "先に Tikpal アプリでログインしてください。",
    denied: "Tikpal アプリがこのミニアプリに記録の読み込みを許可していません。",
    update: "Tikpal アプリを更新すると表示できます。",
    failed: "読み込めませんでした。もう一度お試しください。",
    retry: "もう一度",
    note: "記録は Tikpal Voice の「Moment」から：日付、シーン、分数、最後までできたかだけ。録音や相手の声は残しません。",
  },
  "es-419": {
    intl: "es-419",
    title: "Mis momentos",
    weekLead: (m, n) => `${dur("es-419", m)} para ti esta semana, ${n} ${n === 1 ? "vez" : "veces"}`,
    weekEmpty: "Nada todavía esta semana. ¿Unos minutos para ti esta noche?",
    days: ["L", "M", "M", "J", "V", "S", "D"],
    scene: {
      mask: { name: "Cuidarte", what: "Mascarilla" },
      foot: { name: "Relajarte", what: "Baño de pies" },
      tea: { name: "Hora del té", what: "Pausa para el té" },
      nap: { name: "Siesta", what: "Descanso" },
    },
    times: (n) => `${n} ${n === 1 ? "vez" : "veces"}`,
    duration: (m) => dur("es-419", m),
    month: "Últimas cinco semanas",
    less: "Menos",
    more: "Más",
    minutesUnit: "min",
    share: "Últimos 30 días",
    recent: "Recientes",
    stopped: (m, p) => `Terminó antes · ${m} de ${p} min`,
    loading: "Leyendo tus momentos…",
    emptyTitle: "Todavía no hay momentos",
    emptyText: "Abre Moment en Tikpal Voice y termina uno: aparecerá una flor aquí. O dile a tu compañero:",
    emptyTry: ["“Me voy a poner una mascarilla”", "“Baño de pies, veinte minutos”", "“Avísame en tres minutos cuando esté el té”"],
    recordsOff:
      "Todavía no se guarda nada. La próxima vez que hables con tu compañero, te preguntará si quieres guardar tus momentos; si dices que sí, cada uno aparecerá aquí.",
    offline: "No hay conexión. Inténtalo de nuevo cuando te conectes.",
    signedOut: "Primero inicia sesión en la app de Tikpal.",
    denied: "La app de Tikpal no deja que esta mini app lea tus registros.",
    update: "Actualiza la app de Tikpal para ver esto.",
    failed: "No se pudieron leer. Inténtalo de nuevo.",
    retry: "Reintentar",
    note: "Vienen de Moment en Tikpal Voice: solo el día, la escena, los minutos y si terminó. Sin grabaciones ni su voz.",
  },
};

export const words = (locale: MiniappEnv["locale"]): Words => WORDS[locale] ?? WORDS.en;
