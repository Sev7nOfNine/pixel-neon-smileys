// Genere src/app/emojis_fr.inc : tous les emojis que Windows 11 sait dessiner (Emoji 15.0 et avant),
// avec leur nom et leurs mots-cles en francais (CLDR, via emojibase-data). Mel & Ada.
// Usage : node generer.js   (depuis ce dossier, apres npm install)
const fs = require('fs');
const path = require('path');
const data = require('emojibase-data/fr/data.json');

// Les familles de la fenetre (meme ordre que FAMILLES dans main.cpp)
// 0 VISAGES, 1 COEURS, 2 PERSONNES, 3 ANIMAUX, 4 NOURRITURE, 5 VOYAGES, 6 ACTIVITES, 7 OBJETS, 8 SYMBOLES, 9 DRAPEAUX
const GROUPE_VERS_FAMILLE = {0: 0, 1: 2, 3: 3, 4: 4, 5: 5, 6: 6, 7: 7, 8: 8, 9: 9};
const SOUS_GROUPE_COEURS = 14;
// En plus des coeurs du CLDR : ce qui dit l'amour ailleurs (les emojis restent aussi dans leur famille)
const COEURS_EN_PLUS = ['💋', '💌', '🥰', '😍', '😘', '😻', '🫶', '💏', '💑', '👩‍❤️‍💋‍👩', '👩‍❤️‍👩', '🌹', '💐', '💍', '♾️'];

const garde = data.filter(e => e.group !== 2 && e.group !== undefined && e.version <= 15.0);
const c = s => JSON.stringify(s).replace(/[\u007f-￿]/g, ch => ch); // UTF-8 brut, le compilateur est en /utf-8

let lignes = [];
const familles = Array.from({length: 10}, () => []);
garde.sort((a, b) => a.order - b.order);
garde.forEach((e, i) => {
    const famille = (e.group === 0 && e.subgroup === SOUS_GROUPE_COEURS) ? 1 : GROUPE_VERS_FAMILLE[e.group];
    familles[famille].push(i);
    // Les cinq peaux, seulement pour les emojis a une seule personne (un seul ton)
    const peaux = ['', '', '', '', ''];
    (e.skins || []).forEach(s => { if (typeof s.tone === 'number' && s.version <= 15.0) peaux[s.tone - 1] = s.emoji; });
    const mots = (e.tags || []).join(' ');
    lignes.push(`    {${c(e.emoji)}, ${c(e.label)}, ${c(mots)}, {${peaux.map(c).join(', ')}}},`);
});
COEURS_EN_PLUS.forEach(x => {
    const i = garde.findIndex(e => e.emoji === x);
    if (i >= 0 && !familles[1].includes(i)) familles[1].push(i);
});

const sortie = path.resolve(__dirname, '../../src/app/emojis_fr.inc');
let texte = `// Genere par tools\\emoji-data\\generer.js (emojibase-data ${require('emojibase-data/package.json').version}, CLDR francais).\n`;
texte += `// Ne pas modifier a la main : relancer le script. ${garde.length} emojis.\n`;
texte += `const EmojiDef EMOJIS[] = {\n${lignes.join('\n')}\n};\n\n`;
familles.forEach((f, n) => { texte += `const int FAMILLE_${n}[] = {${f.join(',')}};\n`; });
texte += `const std::span<const int> FAMILLES_INDEX[] = {${familles.map((_, n) => `FAMILLE_${n}`).join(', ')}};\n`;
fs.mkdirSync(path.dirname(sortie), {recursive: true});
fs.writeFileSync(sortie, texte, 'utf8');

// Les noms et mots-cles anglais, dans le MEME ordre que EMOJIS (Mel, 05/12/2026 : l'option anglaise)
const anglais = new Map(require('emojibase-data/en/data.json').map(e => [e.hexcode, e]));
const lignesEn = garde.map(e => {
    const a = anglais.get(e.hexcode);
    if (!a) throw new Error(`pas d'anglais pour ${e.emoji}`);
    return `    {${c(a.label)}, ${c((a.tags || []).join(' '))}},`;
});
const sortieEn = path.resolve(__dirname, '../../src/app/emojis_en.inc');
fs.writeFileSync(sortieEn, `// Genere par tools\\emoji-data\\generer.js (CLDR anglais), meme ordre que emojis_fr.inc.\n` +
    `// Ne pas modifier a la main : relancer le script. ${garde.length} emojis.\n` +
    `const char* const EMOJIS_EN[][2] = {\n${lignesEn.join('\n')}\n};\n`, 'utf8');
console.log(`${garde.length} emojis -> ${sortie}`);
familles.forEach((f, n) => console.log(`  famille ${n} : ${f.length}`));
