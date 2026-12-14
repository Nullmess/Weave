package io.github.nullmess.weave;

/** Budget UI page visible ; ne suspend ni transport, ni gateway, ni opés en cours */
final class PageWorkPolicy {
    private PageWorkPolicy() { }

    static long refreshDelayMillis(int page, boolean activeTransfer) {
        // Retour rapide pour Home en direct et tout transfert en cours
        if (page == 0 || activeTransfer) return 1000L;
        // Texte du terminal arrive par événements ; checks périodiques réconcilient seulement l'état
        if (page == 2) return 1800L;
        // Apps, Fichiers, Réglages reçoivent leurs données via broadcasts ou actions user
        return 2800L;
    }
}
