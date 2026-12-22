// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

class UiFieldsetCheckable extends HTMLElement {
  constructor() {
    super();
    this.addEventListener("change", (event) => {
      if (this.isConnected) this.#syncDisabled(event);
    });
  }

  connectedCallback() {
    this.#syncDisabled();
  }

  #syncDisabled(event) {
    const fieldset = this.closest("fieldset");
    const toggle = this.querySelector('input[type="checkbox"]');
    if (!fieldset || !toggle || (event && event.target !== toggle)) return;

    // The first legend stays interactive when its fieldset is disabled.
    fieldset.disabled = !toggle.checked;
  }
}

customElements.define("ui-fieldset-checkable", UiFieldsetCheckable);
