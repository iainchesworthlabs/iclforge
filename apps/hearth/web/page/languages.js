// The page's text in the languages of Hearth's window. As in Qt, the English text is the key: it
// stands in index.html (data-text) and in the calls to text() in player.js. `%1` is a value.
// A machine made the translations, and no speaker of the languages read them.
const KEY = "hearth-player-language";

export const languages = {
  en: "English",
  fr: "Français",
  de: "Deutsch",
  es: "Español",
  ar: "العربية",
  he: "עברית",
  yi: "ייִדיש",
};
const rightToLeft = ["ar", "he", "yi"];

export const translations = {
  fr: {
    "Hearth player": "Lecteur Hearth",
    "This page plays the sound of Hearth, in time with the other players of the group.": "Cette page joue le son de Hearth, en synchronisation avec les autres lecteurs du groupe.",
    "Name of this player": "Nom de ce lecteur",
    "Start": "Démarrer",
    "Type this code in Hearth:": "Saisissez ce code dans Hearth :",
    "Volume": "Volume",
    "Mute": "Muet",
    "Delay of the loudspeaker (ms)": "Retard du haut-parleur (ms)",
    "If this player is late, for example with a Bluetooth loudspeaker, increase the value.": "Si ce lecteur est en retard, par exemple avec un haut-parleur Bluetooth, augmentez la valeur.",
    "Stop": "Arrêter",
    "Keep this page open and the screen on. Many phones stop the sound of a page in the background.": "Gardez cette page ouverte et l'écran allumé. Beaucoup de téléphones coupent le son d'une page en arrière-plan.",
    "Language": "Langue",
    "Same as the browser": "Celle du navigateur",
    "A machine made this translation, and no speaker checked it.": "Cette traduction a été faite par une machine, et aucun locuteur ne l'a vérifiée.",
    "This player continues in another tab.": "Ce lecteur continue dans un autre onglet.",
    "No connection to Hearth. This page tries again.": "Pas de connexion à Hearth. Cette page réessaie.",
    "Connecting to Hearth.": "Connexion à Hearth.",
    "Setting the clock.": "Réglage de l'horloge.",
    "Playing.": "Lecture en cours.",
    "Paired. Select this player in Hearth and start the music.": "Appairé. Sélectionnez ce lecteur dans Hearth et lancez la musique.",
    "Connected. Select this player in the network players of Hearth. If it is not paired, pair it.": "Connecté. Sélectionnez ce lecteur parmi les lecteurs réseau de Hearth. S'il n'est pas appairé, appairez-le.",
    "Web player (%1)": "Lecteur web (%1)",
    "browser": "navigateur",
  },
  de: {
    "Hearth player": "Hearth-Player",
    "This page plays the sound of Hearth, in time with the other players of the group.": "Diese Seite gibt den Ton von Hearth wieder, synchron mit den anderen Playern der Gruppe.",
    "Name of this player": "Name dieses Players",
    "Start": "Starten",
    "Type this code in Hearth:": "Geben Sie diesen Code in Hearth ein:",
    "Volume": "Lautstärke",
    "Mute": "Stumm",
    "Delay of the loudspeaker (ms)": "Verzögerung des Lautsprechers (ms)",
    "If this player is late, for example with a Bluetooth loudspeaker, increase the value.": "Wenn dieser Player zu spät ist, zum Beispiel mit einem Bluetooth-Lautsprecher, erhöhen Sie den Wert.",
    "Stop": "Stopp",
    "Keep this page open and the screen on. Many phones stop the sound of a page in the background.": "Lassen Sie diese Seite offen und den Bildschirm eingeschaltet. Viele Telefone stoppen den Ton einer Seite im Hintergrund.",
    "Language": "Sprache",
    "Same as the browser": "Wie der Browser",
    "A machine made this translation, and no speaker checked it.": "Diese Übersetzung wurde maschinell erstellt und von niemandem geprüft, der die Sprache spricht.",
    "This player continues in another tab.": "Dieser Player läuft in einem anderen Tab weiter.",
    "No connection to Hearth. This page tries again.": "Keine Verbindung zu Hearth. Diese Seite versucht es erneut.",
    "Connecting to Hearth.": "Verbindung zu Hearth wird hergestellt.",
    "Setting the clock.": "Die Uhr wird gestellt.",
    "Playing.": "Wiedergabe läuft.",
    "Paired. Select this player in Hearth and start the music.": "Gekoppelt. Wählen Sie diesen Player in Hearth aus und starten Sie die Musik.",
    "Connected. Select this player in the network players of Hearth. If it is not paired, pair it.": "Verbunden. Wählen Sie diesen Player bei den Netzwerk-Playern von Hearth aus. Wenn er nicht gekoppelt ist, koppeln Sie ihn.",
    "Web player (%1)": "Web-Player (%1)",
    "browser": "Browser",
  },
  es: {
    "Hearth player": "Reproductor de Hearth",
    "This page plays the sound of Hearth, in time with the other players of the group.": "Esta página reproduce el sonido de Hearth, sincronizada con los demás reproductores del grupo.",
    "Name of this player": "Nombre de este reproductor",
    "Start": "Iniciar",
    "Type this code in Hearth:": "Escribe este código en Hearth:",
    "Volume": "Volumen",
    "Mute": "Silencio",
    "Delay of the loudspeaker (ms)": "Retardo del altavoz (ms)",
    "If this player is late, for example with a Bluetooth loudspeaker, increase the value.": "Si este reproductor va con retraso, por ejemplo con un altavoz Bluetooth, aumenta el valor.",
    "Stop": "Detener",
    "Keep this page open and the screen on. Many phones stop the sound of a page in the background.": "Mantén esta página abierta y la pantalla encendida. Muchos teléfonos detienen el sonido de una página en segundo plano.",
    "Language": "Idioma",
    "Same as the browser": "El del navegador",
    "A machine made this translation, and no speaker checked it.": "Esta traducción la hizo una máquina y ningún hablante la ha revisado.",
    "This player continues in another tab.": "Este reproductor continúa en otra pestaña.",
    "No connection to Hearth. This page tries again.": "Sin conexión con Hearth. Esta página lo intenta de nuevo.",
    "Connecting to Hearth.": "Conectando con Hearth.",
    "Setting the clock.": "Ajustando el reloj.",
    "Playing.": "Reproduciendo.",
    "Paired. Select this player in Hearth and start the music.": "Emparejado. Selecciona este reproductor en Hearth e inicia la música.",
    "Connected. Select this player in the network players of Hearth. If it is not paired, pair it.": "Conectado. Selecciona este reproductor entre los reproductores de red de Hearth. Si no está emparejado, emparéjalo.",
    "Web player (%1)": "Reproductor web (%1)",
    "browser": "navegador",
  },
  ar: {
    "Hearth player": "مشغّل Hearth",
    "This page plays the sound of Hearth, in time with the other players of the group.": "تشغّل هذه الصفحة صوت Hearth بالتزامن مع المشغّلات الأخرى في المجموعة.",
    "Name of this player": "اسم هذا المشغّل",
    "Start": "ابدأ",
    "Type this code in Hearth:": "اكتب هذا الرمز في Hearth:",
    "Volume": "مستوى الصوت",
    "Mute": "كتم",
    "Delay of the loudspeaker (ms)": "تأخير مكبّر الصوت (مللي ثانية)",
    "If this player is late, for example with a Bluetooth loudspeaker, increase the value.": "إذا كان هذا المشغّل متأخرًا، مثلًا مع مكبّر صوت Bluetooth، فزِد القيمة.",
    "Stop": "إيقاف",
    "Keep this page open and the screen on. Many phones stop the sound of a page in the background.": "أبقِ هذه الصفحة مفتوحة والشاشة مضاءة. توقف هواتف كثيرة صوت الصفحة التي تعمل في الخلفية.",
    "Language": "اللغة",
    "Same as the browser": "لغة المتصفّح",
    "A machine made this translation, and no speaker checked it.": "هذه الترجمة آلية، ولم يراجعها أي متحدث باللغة.",
    "This player continues in another tab.": "يستمر هذا المشغّل في علامة تبويب أخرى.",
    "No connection to Hearth. This page tries again.": "لا يوجد اتصال بـ Hearth. تعيد هذه الصفحة المحاولة.",
    "Connecting to Hearth.": "جارٍ الاتصال بـ Hearth.",
    "Setting the clock.": "جارٍ ضبط الساعة.",
    "Playing.": "قيد التشغيل.",
    "Paired. Select this player in Hearth and start the music.": "تم الإقران. حدّد هذا المشغّل في Hearth وابدأ الموسيقى.",
    "Connected. Select this player in the network players of Hearth. If it is not paired, pair it.": "تم الاتصال. حدّد هذا المشغّل ضمن مشغّلات الشبكة في Hearth. إذا لم يكن مقترنًا، فأقرنه.",
    "Web player (%1)": "مشغّل ويب (%1)",
    "browser": "متصفّح",
  },
  he: {
    "Hearth player": "הנגן של Hearth",
    "This page plays the sound of Hearth, in time with the other players of the group.": "הדף הזה משמיע את הצליל של Hearth, בתזמון עם שאר הנגנים בקבוצה.",
    "Name of this player": "השם של הנגן הזה",
    "Start": "התחילו",
    "Type this code in Hearth:": "הקלידו את הקוד הזה ב-Hearth:",
    "Volume": "עוצמת קול",
    "Mute": "השתקה",
    "Delay of the loudspeaker (ms)": "ההשהיה של הרמקול (מילישניות)",
    "If this player is late, for example with a Bluetooth loudspeaker, increase the value.": "אם הנגן הזה מאחר, למשל עם רמקול Bluetooth, הגדילו את הערך.",
    "Stop": "עצרו",
    "Keep this page open and the screen on. Many phones stop the sound of a page in the background.": "השאירו את הדף הזה פתוח ואת המסך דלוק. טלפונים רבים עוצרים את הצליל של דף שפועל ברקע.",
    "Language": "שפה",
    "Same as the browser": "כמו בדפדפן",
    "A machine made this translation, and no speaker checked it.": "התרגום הזה נעשה במכונה, ואף דובר של השפה לא בדק אותו.",
    "This player continues in another tab.": "הנגן הזה ממשיך בכרטיסייה אחרת.",
    "No connection to Hearth. This page tries again.": "אין חיבור ל-Hearth. הדף הזה מנסה שוב.",
    "Connecting to Hearth.": "מתחבר ל-Hearth.",
    "Setting the clock.": "מכוון את השעון.",
    "Playing.": "מנגן.",
    "Paired. Select this player in Hearth and start the music.": "הצימוד הושלם. בחרו בנגן הזה ב-Hearth והפעילו את המוזיקה.",
    "Connected. Select this player in the network players of Hearth. If it is not paired, pair it.": "מחובר. בחרו בנגן הזה בין נגני הרשת של Hearth. אם הוא לא מצומד, צמדו אותו.",
    "Web player (%1)": "נגן אינטרנט (%1)",
    "browser": "דפדפן",
  },
  yi: {
    "Hearth player": "דער Hearth־שפּילער",
    "This page plays the sound of Hearth, in time with the other players of the group.": "דאָס בלאַט שפּילט דעם קלאַנג פֿון Hearth, צוזאַמען אין צײַט מיט די אַנדערע שפּילערס אין דער גרופּע.",
    "Name of this player": "דער נאָמען פֿון דעם שפּילער",
    "Start": "אָנהייבן",
    "Type this code in Hearth:": "שרײַבט אַרײַן דעם קאָד אין Hearth:",
    "Volume": "וואָלום",
    "Mute": "שטום",
    "Delay of the loudspeaker (ms)": "די פֿאַרשפּעטונג פֿון דעם הילכער (מיליסעקונדעס)",
    "If this player is late, for example with a Bluetooth loudspeaker, increase the value.": "אויב דער שפּילער פֿאַרשפּעטיקט זיך, למשל מיט אַ Bluetooth־הילכער, פֿאַרגרעסערט דעם ווערט.",
    "Stop": "אָפּשטעלן",
    "Keep this page open and the screen on. Many phones stop the sound of a page in the background.": "האַלט דאָס בלאַט אָפֿן און דעם עקראַן אָנגעצונדן. אַ סך טעלעפֿאָנען שטעלן אָפּ דעם קלאַנג פֿון אַ בלאַט אין הינטערגרונט.",
    "Language": "שפּראַך",
    "Same as the browser": "ווי אין בלעטערער",
    "A machine made this translation, and no speaker checked it.": "אַ מאַשין האָט געמאַכט די איבערזעצונג, און קיין רעדער פֿון דער שפּראַך האָט זי נישט איבערגעקוקט.",
    "This player continues in another tab.": "דער שפּילער גייט ווײַטער אין אַן אַנדער טאַב.",
    "No connection to Hearth. This page tries again.": "קיין פֿאַרבינדונג מיט Hearth. דאָס בלאַט פּרוּווט נאָך אַ מאָל.",
    "Connecting to Hearth.": "מע פֿאַרבינדט זיך מיט Hearth.",
    "Setting the clock.": "מע שטעלט אָן דעם זייגער.",
    "Playing.": "עס שפּילט.",
    "Paired. Select this player in Hearth and start the music.": "געפּאָרט. קלײַבט אויס דעם שפּילער אין Hearth און הייבט אָן די מוזיק.",
    "Connected. Select this player in the network players of Hearth. If it is not paired, pair it.": "פֿאַרבונדן. קלײַבט אויס דעם שפּילער צווישן די נעץ־שפּילערס פֿון Hearth. אויב ער איז נישט געפּאָרט, פּאָרט אים.",
    "Web player (%1)": "וועב־שפּילער (%1)",
    "browser": "בלעטערער",
  },
};

// What the person chose, or nothing for the browser's language.
export function chosen() {
  const code = localStorage.getItem(KEY);
  return code in languages ? code : "";
}

export function choose(code) {
  if (code) {
    localStorage.setItem(KEY, code);
  } else {
    localStorage.removeItem(KEY);
  }
}

// The first of the browser's languages that the page has.
export function language() {
  const wanted = navigator.languages.map((tag) => tag.toLowerCase().split("-")[0].replace(/^iw$/, "he"));
  return chosen() || wanted.find((code) => code in languages) || "en";
}

export function text(english, value = "") {
  return (translations[language()]?.[english] ?? english).replace("%1", () => value);
}

// Puts the page in the language. The English text of an element is kept in data-text.
export function translate() {
  const code = language();
  document.documentElement.lang = code;
  document.documentElement.dir = rightToLeft.includes(code) ? "rtl" : "ltr";
  for (const element of document.querySelectorAll("[data-text]")) {
    element.dataset.text ||= element.textContent;
    element.textContent = text(element.dataset.text);
  }
}
