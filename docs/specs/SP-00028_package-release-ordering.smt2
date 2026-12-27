; SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
;
; SPDX-License-Identifier: Apache-2.0

(set-logic ALL)

; Represent the segments after the hyphen in the supported revisions.
; A development build continues after next-number with the suffix
; ~alpha.<channel>.<run>. The fixed ~alpha. and the periods are not
; fields: the package comparators give punctuation special treatment.
; str.< is used for the alphabetic fragments of the supported forms.
(declare-datatype Release
    ((release
        (leading-number Int)
        (has-tilde Bool)
        (letters String)
        (next-number Int)
        (has-suffix Bool)
        (channel String)
        (run-number Int))))

; DEB compares the leading digits, then the non-digit run, where a
; tilde sorts before everything, even the end of the string, and then
; the following digits. The string fields only take fixed values, and
; their order under the DEB and RPM string rules matches str.<.
(define-fun deb-less ((left Release) (right Release)) Bool
    (ite (distinct (leading-number left) (leading-number right))
        (< (leading-number left) (leading-number right))
        (ite (distinct (has-tilde left) (has-tilde right))
            (has-tilde left)
            (ite (distinct (letters left) (letters right))
                (str.< (letters left) (letters right))
                (ite (distinct (next-number left) (next-number right))
                    (< (next-number left) (next-number right))
                    (ite (distinct (has-suffix left) (has-suffix right))
                        (has-suffix left)
                        (ite (distinct (channel left) (channel right))
                            (str.< (channel left) (channel right))
                            (< (run-number left) (run-number right)))))))))

; RPM skips periods, handles a tilde before any other segment, and
; places it before the end of the string. It compares alphabetic
; segments as strings and numeric segments as integers.
(define-fun rpm-less ((left Release) (right Release)) Bool
    (ite (distinct (leading-number left) (leading-number right))
        (< (leading-number left) (leading-number right))
        (ite (distinct (has-tilde left) (has-tilde right))
            (has-tilde left)
            (ite (distinct (letters left) (letters right))
                (str.< (letters left) (letters right))
                (ite (distinct (next-number left) (next-number right))
                    (< (next-number left) (next-number right))
                    (ite (distinct (has-suffix left) (has-suffix right))
                        (has-suffix left)
                        (ite (distinct (channel left) (channel right))
                            (str.< (channel left) (channel right))
                            (< (run-number left) (run-number right)))))))))

(define-fun older-in-both ((left Release) (right Release)) Bool
    (and (deb-less left right) (rpm-less left right)))

; The plugin SemVer has a fixed core and either no prerelease or the
; identifiers alpha, channel, and run. The tag has no prerelease.
(define-fun semver-less ((left Release) (right Release)) Bool
    (and (has-suffix left)
        (or (not (has-suffix right))
            (str.< (channel left) (channel right))
            (and (= (channel left) (channel right))
                (< (run-number left) (run-number right))))))

(define-fun older-in-all ((left Release) (right Release)) Bool
    (and (older-in-both left right) (semver-less left right)))

(define-fun local-default () Release
    (release 0 true "a" 0 false "" 0))                ; 0~a0
(define-fun github-pr ((run Int)) Release
    (release 0 true "gh" 0 true "pr" run))            ; 0~gh0~alpha.pr.<run>
(define-fun github-queued ((run Int)) Release
    (release 0 true "gh" 0 true "queued" run))        ; 0~gh0~alpha.queued.<run>
(define-fun github-trunk ((run Int)) Release
    (release 0 true "gh" 0 true "trunk" run))         ; 0~gh0~alpha.trunk.<run>
(define-fun github-tag () Release
    (release 0 true "gh" 1 false "" 0))               ; 0~gh1
(define-fun ubuntu-package ((revision Int)) Release
    (release 0 false "ubuntu" revision false "" 0))   ; 0ubuntuN
(define-fun fedora-package ((revision Int) (dist Int)) Release
    (release revision false "fc" dist false "" 0))    ; N.fcM

(declare-const pr-run Int)
(declare-const queued-run Int)
(declare-const trunk-run Int)
(declare-const older-run Int)
(declare-const newer-run Int)
(declare-const ubuntu-revision Int)
(declare-const fedora-release Int)
(declare-const fedora-dist Int)
(assert (>= pr-run 1))
(assert (>= queued-run 1))
(assert (>= trunk-run 1))
(assert (>= older-run 1))
(assert (> newer-run older-run))
(assert (>= ubuntu-revision 1))
(assert (>= fedora-release 1))
(assert (>= fedora-dist 1))

(echo "The assumptions are consistent")
(check-sat)

; Each subsequent assertion asks for a counterexample and must return unsat.
(echo "Local default < GitHub pull request (DEB and RPM)")
(push 1)
(assert (not (older-in-both local-default (github-pr pr-run))))
(check-sat)
(pop 1)

(echo "GitHub pull request < GitHub merge queue (SemVer, DEB and RPM)")
(push 1)
(assert (not (older-in-all (github-pr pr-run) (github-queued queued-run))))
(check-sat)
(pop 1)

(echo "GitHub merge queue < GitHub trunk (SemVer, DEB and RPM)")
(push 1)
(assert (not (older-in-all (github-queued queued-run) (github-trunk trunk-run))))
(check-sat)
(pop 1)

(echo "GitHub trunk < GitHub tag (SemVer, DEB and RPM)")
(push 1)
(assert (not (older-in-all (github-trunk trunk-run) github-tag)))
(check-sat)
(pop 1)

(echo "Run numbers order the builds within pull request, merge queue and trunk (SemVer, DEB and RPM)")
(push 1)
(assert
    (not (and
        (older-in-all (github-pr older-run) (github-pr newer-run))
        (older-in-all (github-queued older-run) (github-queued newer-run))
        (older-in-all (github-trunk older-run) (github-trunk newer-run)))))
(check-sat)
(pop 1)

(echo "GitHub tag < 0ubuntuN (DEB)")
(push 1)
(assert (not (deb-less github-tag (ubuntu-package ubuntu-revision))))
(check-sat)
(pop 1)

(echo "GitHub tag < N.fcM (RPM)")
(push 1)
(assert (not (rpm-less github-tag (fedora-package fedora-release fedora-dist))))
(check-sat)
(pop 1)

; The pairs that are not adjacent in the adopted order.
(echo "Local default < GitHub merge queue, trunk and tag (DEB and RPM)")
(push 1)
(assert
    (not (and
        (older-in-both local-default (github-queued queued-run))
        (older-in-both local-default (github-trunk trunk-run))
        (older-in-both local-default github-tag))))
(check-sat)
(pop 1)

(echo "GitHub pull request < GitHub trunk and tag, and merge queue < tag (SemVer, DEB and RPM)")
(push 1)
(assert
    (not (and
        (older-in-all (github-pr pr-run) (github-trunk trunk-run))
        (older-in-all (github-pr pr-run) github-tag)
        (older-in-all (github-queued queued-run) github-tag))))
(check-sat)
(pop 1)

(echo "Local default, pull request, merge queue and trunk < 0ubuntuN (DEB)")
(push 1)
(assert
    (not (and
        (deb-less local-default (ubuntu-package ubuntu-revision))
        (deb-less (github-pr pr-run) (ubuntu-package ubuntu-revision))
        (deb-less (github-queued queued-run) (ubuntu-package ubuntu-revision))
        (deb-less (github-trunk trunk-run) (ubuntu-package ubuntu-revision)))))
(check-sat)
(pop 1)

(echo "Local default, pull request, merge queue and trunk < N.fcM (RPM)")
(push 1)
(assert
    (not (and
        (rpm-less local-default (fedora-package fedora-release fedora-dist))
        (rpm-less (github-pr pr-run) (fedora-package fedora-release fedora-dist))
        (rpm-less (github-queued queued-run) (fedora-package fedora-release fedora-dist))
        (rpm-less (github-trunk trunk-run) (fedora-package fedora-release fedora-dist)))))
(check-sat)
(pop 1)

(echo "deb-less is transitive")
(push 1)
(declare-const a Release)
(declare-const b Release)
(declare-const c Release)
(assert (and (deb-less a b) (deb-less b c) (not (deb-less a c))))
(check-sat)
(pop 1)

(echo "rpm-less is transitive")
(push 1)
(declare-const a Release)
(declare-const b Release)
(declare-const c Release)
(assert (and (rpm-less a b) (rpm-less b c) (not (rpm-less a c))))
(check-sat)
(pop 1)
