// The text with the phonemes of speech_phonemes.h. Before this is included there has to be a SayState with
// queue, queue_len, total_internal_samples, is_question and expanded, and push_phone().
#ifndef SPEECH_TEXT_H_
#define SPEECH_TEXT_H_

static void expand_input_text(SayState* st, const char* raw) {
    uint32_t out = 0;
    st->is_question = 0;
    if (!raw || raw[0] == '\0') {
        raw = "HELLO TRACKER";
    }
    for (uint32_t i = 0; raw[i] != '\0' && out < sizeof(st->expanded) - 8; i++) {
        char c = to_upper(raw[i]);
        if (c == '?') st->is_question = 1;
        if (c >= '0' && c <= '9') {
            if (out > 0 && st->expanded[out - 1] != ' ') st->expanded[out++] = ' ';
            const char* w = kDigitWords[c - '0'];
            for (uint32_t k = 0; w[k] != '\0' && out < sizeof(st->expanded) - 2; k++) {
                st->expanded[out++] = w[k];
            }
            st->expanded[out++] = ' ';
        } else if (c == '+') {
            const char w[] = " PLUS ";
            for (uint32_t k = 0; w[k] != '\0' && out < sizeof(st->expanded) - 2; k++)
                st->expanded[out++] = w[k];
        } else if (c == '@') {
            const char w[] = " AT ";
            for (uint32_t k = 0; w[k] != '\0' && out < sizeof(st->expanded) - 2; k++)
                st->expanded[out++] = w[k];
        } else {
            st->expanded[out++] = c;
        }
    }
    st->expanded[out] = '\0';
}

static void text_to_phonemes(SayState* st, const char* raw) {
    st->queue_len = 0;
    st->total_internal_samples = 0;
    expand_input_text(st, raw);

    // Small leading silence
    push_phone(st, PH_PAU_WORD, 0);

    const char* txt = st->expanded;
    int tlen = (int)str_len_max(txt, sizeof(st->expanded) - 1);
    int i = 0;
    uint8_t first_vowel_in_word = 1;

    while (i < tlen && st->queue_len < SAY_MAX_PHONES - 4) {
        char c = txt[i];
        // Raw phoneme bracket mode: [HH EH L OW]
        if (c == '[') {
            i++;
            while (i < tlen && txt[i] != ']') {
                while (i < tlen && txt[i] == ' ') i++;
                if (i >= tlen || txt[i] == ']') break;
                char tok[3] = { 0, 0, 0 };
                int tl = 0;
                while (i < tlen && is_alpha(txt[i]) && tl < 2) {
                    tok[tl++] = txt[i++];
                }
                while (i < tlen && is_alpha(txt[i])) i++;
                for (uint32_t k = 0; k < NUM_PHONE_NAMES; k++) {
                    if (kPhoneNames[k].name[0] == tok[0] && kPhoneNames[k].name[1] == tok[1]) {
                        push_phone(st, kPhoneNames[k].id, 0);
                        break;
                    }
                }
            }
            if (i < tlen && txt[i] == ']') i++;
            continue;
        }

        if (!is_alpha(c)) {
            first_vowel_in_word = 1;
            if (c == ',' || c == ';' || c == ':') {
                push_phone(st, PH_PAU_COMMA, 0);
            } else if (c == '.' || c == '!' || c == '?') {
                push_phone(st, PH_PAU_PERIOD, 0);
            } else if (c == ' ' || c == '-') {
                if (st->queue_len > 0 && st->queue[st->queue_len - 1].phone_id < PH_PAU_WORD) {
                    push_phone(st, PH_PAU_WORD, 0);
                }
            }
            i++;
            continue;
        }

        // Special full word: AMIGA (5 phonemes)
        if (i + 5 <= tlen && (i == 0 || !is_alpha(txt[i - 1])) &&
            (i + 5 == tlen || !is_alpha(txt[i + 5])) &&
            txt[i] == 'A' && txt[i + 1] == 'M' && txt[i + 2] == 'I' &&
            txt[i + 3] == 'G' && txt[i + 4] == 'A') {
            push_phone(st, PH_AX, 0);
            push_phone(st, PH_M, 0);
            push_phone(st, PH_IY, 1);
            push_phone(st, PH_G, 0);
            push_phone(st, PH_AX, 0);
            i += 5;
            first_vowel_in_word = 0;
            continue;
        }

        // Match against LTS rules
        int matched = 0;
        for (uint32_t r = 0; r < NUM_LTS_RULES; r++) {
            const LtsRule* rule = &kLtsRules[r];
            int mlen = (int)str_len_max(rule->mid, 7);
            if (mlen <= 0 || i + mlen > tlen) continue;

            int eq = 1;
            for (int k = 0; k < mlen; k++) {
                if (txt[i + k] != rule->mid[k]) { eq = 0; break; }
            }
            if (!eq) continue;

            if (!match_left(rule->left, txt, i)) continue;
            if (!match_right(rule->right, txt, i + mlen, tlen)) continue;

            for (int k = 0; k < 4; k++) {
                uint8_t ph = rule->out[k];
                if (ph == 0) break;
                uint8_t stress = 0;
                if (first_vowel_in_word && (kPhoneTable[ph].flags & PF_VOWEL)) {
                    stress = 1;
                    first_vowel_in_word = 0;
                }
                push_phone(st, ph, stress);
            }
            i += mlen;
            matched = 1;
            break;
        }
        if (!matched) {
            i++;
        }
    }

    // Trailing release silence
    push_phone(st, PH_PAU_WORD, 0);
}

#endif /* SPEECH_TEXT_H_ */
