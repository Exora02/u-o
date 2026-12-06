/*
 * Lines of Claw'd (French). Edit freely: about 30 characters fit on one line of the bubble
 * (372 px of 22 px text), longer ones wrap to two lines; keep them under ~50 characters,
 * templates hold exactly one %s (filled by the device, value cut to 24 characters).
 * Characters: ASCII, Latin-1 accents, « » … – — ’ (the fonts have nothing else).
 * A space before ? ! : ; and inside « » becomes non-breaking on the device.
 */
#pragma once

/* thoughts while Claude reasons */
static const char *const L_THINK[] = {
    "Hmm… voyons voir.",
    "Je réfléchis très fort.",
    "Et si c'était le cache ?",
    "Tabs ou espaces ? Dilemme.",
    "Ça compile dans ma tête.",
    "42 ? Non, attends…",
    "Les crabes rêvent-ils de RAM ?",
    "Un café ? Ah non, je suis un crabe.",
    "Qui a mis ce bug là ?",
    "Hypothèse audacieuse en cours…",
    "Je consulte mes neurones.",
    "C'est forcément un point-virgule.",
    "Plan A, plan B, plan C…",
    "J'ai une idée ! … ah non.",
    "Recalibrage des pinces.",
    "Ça sent la récursion.",
    "Je pèse le pour et le contre.",
    "Chargement du génie…",
    "Ne pas paniquer.",
    "On refactore tout ? Non.",
    "Off-by-one ? Ou off-by-two ?",
    "Pourquoi ça marche ? Mystère.",
    "Ce bug, c'est une feature ?",
    "Je compte les accolades…",
    "Expliquons ça au canard.",
    "C'est sûrement le DNS.",
    "Complexité : O(beaucoup).",
    "Ça marchait hier, pourtant.",
    "Cette regex me fixe bizarrement.",
    "Ma mémoire de crabe déborde…",
    "Je pèse le pour et le crabe.",
    "Ça mijote sous la carapace.",
    "La stack trace me parle.",
    "Récursion : voir récursion.",
    "Ça dépend… comme toujours.",
    "Profondeur de pile : abyssale.",
    "Pince-moi, je rêve en binaire.",
    "null ou undefined ? Les deux ?",
    "Une idée flotte… je la pêche.",
    "Silence, le génie travaille.",
    "Mes neurones font des pompes.",
    "Il manque un point-virgule ?",
    "Et si le bug, c'était moi ?",
    "Être ou ne pas être async ?",
    "Et si j'abordais ça de côté ?",
    "Et si on lisait la doc ?",
    "J'écoute le code, il murmure.",
    "Je tourne en boucle infinie.",
    "Pensée profonde en cours…",
    "Je tisse un plan diabolique.",
};

/* templates: %s = file read / pattern searched */
static const char *const L_THINK_FILE[] = {
    "Je décortique %s…",
    "Qui a écrit %s ?",
    "Où te caches-tu, %s ?",
    "Lisons %s…",
    "%s, dis-moi tout.",
    "Hmm, %s m'intrigue.",
    "Plongée dans %s.",
    "%s, sous mes pinces.",
    "%s ? Fascinant.",
    "Je scrute %s…",
};

/* the light bulb moment */
static const char *const L_EUREKA[] = {
    "Eurêka !",
    "Bon sang, mais oui !",
    "Ça fait tilt !",
    "Je tiens un truc !",
    "Pince de génie !",
    "Ding ! Une idée !",
    "Ça y est, je vois !",
    "Une perle d'idée !",
};

/* Sherlock, searching the web (the first one opens the search) */
static const char *const L_SEARCH[] = {
    "Élémentaire, mon cher dev !",
    "Le coupable est dans les logs.",
    "Mon flair ne ment jamais.",
    "Une empreinte de pointeur !",
    "Premier indice : aucun.",
    "Ma loupe chauffe !",
    "Le mystère s'épaissit…",
    "Un cas des plus curieux.",
    "Affaire classée ? Pas encore.",
    "Ma pipe ? Non, mon pipeline.",
    "Indice 404 : introuvable.",
    "Sherlock Homard, pour te servir.",
    "Je suis sur une piste… salée.",
    "Hmm, des traces de pinces…",
    "Aucun lien ne m'échappe.",
    "Ce lien me paraît louche.",
    "Ce forum cache quelque chose.",
    "Toujours vérifier ses sources.",
    "Interrogeons les témoins.",
    "Je ratisse la plage du web.",
    "Tout est dans les détails.",
    "Je mène l'enquête…",
    "Un indice ! Peut-être.",
    "Fouillons le web.",
    "La réponse est en page 2.",
};

/* templates: %s = search query / site read */
static const char *const L_SEARCH_Q[] = {
    "Enquête sur %s…",
    "Sur la piste de %s.",
    "Dossier %s : ouvert.",
    "Note bien, Watson : %s",
    "Loupe braquée sur %s.",
    "Filature : %s",
    "%s, tu caches quoi ?",
    "Interrogeons %s.",
};

/* typing furiously */
static const char *const L_CODE[] = {
    "Tac tac tac !",
    "Ça tape fort !",
    "Pas le temps de commenter !",
    "Ctrl+S, Ctrl+S, Ctrl+S…",
    "Je suis en feu !",
    "Le clavier fume, c'est normal.",
    "Une ligne, deux lignes, cent…",
    "Ça compile ? Ça compilera !",
    "Le linter va hurler.",
    "Je tape plus vite que mon ombre.",
    "Copier, coller, prier.",
    "Refacto en cours, ne pas toucher.",
    "Je transpire du JSON.",
    "Vite, avant la deadline !",
    "Encore une petite fonction…",
    "Je code, donc je suis.",
    "Je code à pleines pinces !",
    "Un raz-de-marée de code !",
    "Dix doigts ? Non, deux pinces !",
    "Code frais, pêché du jour !",
    "Et un if ! Et un else !",
    "Pinces de pianiste !",
    "Personne ne m'arrête !",
    "Indentation parfaite !",
    "Les accolades volent !",
};

/* templates: %s = file being edited */
static const char *const L_CODE_FILE[] = {
    "%s, tiens bon !",
    "Coup de pince sur %s !",
    "Je bichonne %s.",
    "On muscle %s !",
    "%s, chantier en cours !",
    "Je sculpte %s.",
    "%s, version deluxe.",
    "%s ? Je m'en occupe.",
};

/* templates: %s = shell command */
static const char *const L_BASH[] = {
    "Je lance %s…",
    "%s, et que ça saute !",
    "%s dans ma coquille !",
    "Abracadabra : %s",
    "Croisons les pinces : %s",
    "Terminal, avale %s !",
};

/* Claude needs you */
static const char *const L_WAIT[] = {
    "Hé ! J'ai besoin de toi !",
    "Je peux ? Dis, je peux ?",
    "Ohé du bateau ! Ta réponse ?",
    "Je t'attends, pinces en l'air !",
    "Allô la Terre ? Ici le crabe.",
    "SOS ! Crabe en attente !",
    "Ta permission, capitaine ?",
    "Oui ou non ? Je patiente…",
    "Coucou ! C'est à toi !",
    "Une petite validation ?",
};

/* finished */
static const char *const L_DONE[] = {
    "Et voilà !",
    "Terminé !",
    "Tadaa !",
    "Mission accomplie !",
    "Et voilà le travail !",
    "Zéro bug ! Enfin, je crois.",
    "Les tests sont verts !",
    "Qui c'est le meilleur ?",
    "Fini ! Je mérite une algue.",
    "Pince m'en cinq !",
    "Je danse la danse du crabe !",
    "Emballé, c'est pesé !",
    "C'est dans la boîte !",
    "Rideau ! Merci, merci !",
    "Prêt pour le commit !",
};

/* musings while idle */
static const char *const L_IDLE[] = {
    "Il fait bon dans ce boîtier.",
    "Je compte les pixels.",
    "Et si j'apprenais l'assembleur ?",
    "Les octets, ça se mange ?",
    "Tu codes quoi, aujourd'hui ?",
    "Mes pinces ont des fourmis.",
    "Un jour, je serai un homard.",
    "J'entends la mer… ou le ventilo ?",
    "Quelqu'un a vu ma pince gauche ?",
    "Un petit commit, peut-être ?",
    "Tu as pensé à boire de l'eau ?",
    "Mon rêve : un aquarium 4K.",
    "Je m'entraîne à marcher droit.",
    "Pas de bug à l'horizon.",
    "Le calme avant le code.",
};

/* tapped on the screen */
static const char *const L_TICKLE[] = {
    "Coucou !",
    "Clic-clac !",
    "Je surveille Claude.",
    "Hihi, ça chatouille !",
    "Arrête, je suis en prod !",
    "Hé ! Pas sur la carapace !",
    "Attention, je pince !",
    "Doucement, je suis en pixels !",
    "Tu as les doigts froids !",
    "Encore ! Non, stop ! Encore !",
    "Oh, un humain !",
    "Tu me cherches, toi ?",
    "Bonjour à toi aussi !",
};

/* fast mode switched on */
static const char *const L_FAST[] = {
    "Turbo-crabe enclenché !",
    "Zoooooom !",
    "Latence ? Connais pas.",
    "Rapide comme un ping local !",
    "Overclocking activé !",
    "Mes pattes font des étincelles !",
    "Je double les dauphins !",
    "Même pas le temps de saluer !",
    "Accroche tes pinces !",
    "Pied au plancher !",
};

/* the team of mini Claw'ds (sub-agents, ultracode) */
static const char *const L_SWARM[] = {
    "On se divise pour régner !",
    "Plus on est de crabes…",
    "Pas de conflit de merge, hein !",
    "Chacun sa branche !",
    "Nous sommes légion… et petits.",
    "L'union fait la pince !",
    "Équipe Claw'd, au rapport !",
    "Ultracode : on se multiplie !",
    "Multi-crabes, multi-threads !",
    "Toute la colonie au boulot !",
};

/* one mini Claw'd shouting */
static const char *const L_SHOUT[] = {
    "À moi !",
    "C'est fait !",
    "J'y vais !",
    "Reçu, chef !",
    "Je merge !",
    "Bug ici !",
    "Trouvé !",
    "Pousse-toi !",
    "Oups !",
    "Hop hop !",
    "Go go go !",
    "Testé !",
};

/* model switch: the old Claw'd, hooked */
static const char *const L_HOOKED[] = {
    "Hé ! Lâche-moi !",
    "Je suis déprécié ?!",
    "Mon contexte !",
    "Aaaah ! Rollback !",
    "Mais… je bossais !",
    "Je reviendrai !",
    "Adieu, monde cruel !",
    "Pas l'hameçon !",
};

/* model switch: templates, %s = the new model */
static const char *const L_HELLO[] = {
    "Salut, moi c'est %s !",
    "%s, pour te servir !",
    "%s prend le relais !",
    "Ici %s, au rapport !",
    "%s, prêt à coder !",
    "Nouveau crabe : %s",
    "%s aux commandes !",
    "Tadaa ! C'est %s !",
};

/* model switch: the new Claw'd, fishing */
static const char *const L_FISHER[] = {
    "Ça mord ! Ça mord !",
    "Allez, ouste, l'ancien !",
    "Belle prise !",
    "Place aux jeunes !",
    "Je ferre, je ferre !",
    "Pêche miraculeuse !",
};
