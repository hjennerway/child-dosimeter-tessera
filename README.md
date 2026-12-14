# Child Dosimeter for Tessera

Use a Tessera touchscreen to review and record doses in [Child Medication Dosage for Home Assistant](https://github.com/hjennerway/child-dosimeter). Home Assistant owns the child profiles, medicine settings, warnings and history. The screen needs no separate account or API token.

**Use this as a record of medicine already given.** Check the amount in milligrams before confirming. The colours, presets and time indicators cannot establish whether a dose is suitable. Follow the medicine label and your clinician's advice.

## Install

1. Configure the child in Home Assistant and check that the two 24-hour medication sensors are available.
2. For automatic pairing and the second medicine's history, create a script in Home Assistant under **Settings → Automations & scenes → Scripts**. In **Edit in YAML**, paste the [lookup script](home-assistant/child_dosimeter_lookup.yaml) and save it as **Child Dosimeter lookup**. Check that its entity ID is `script.child_dosimeter_lookup`. One script serves all children. It only reads medication sensors.
3. On the target screen in Tessera, open **Plugins → Add with a link**. Enter `https://github.com/hjennerway/child-dosimeter-tessera` and select **Test a branch** with `main`. Review the permissions, add the plugin and install the queued build. Requires Tessera plugin API 0.31 or newer.
4. Add **one Child medication tile per child** from **Plugins**. Set **Entity** to either of the child's 24-hour sensors. Leave **Second sensor override** empty and enable **Show paracetamol** and **Show ibuprofen** under **Medicines**. The touchscreen shows paracetamol first and ibuprofen second. The editor preview shows the child's name.
5. Save the layout. To record or correct entries, the screen's ESPHome device must be allowed to perform Home Assistant actions. For a shared screen, consider hiding the editing controls.

See the [Tessera installation guide](https://tessera-maxgramser.on-forge.com/docs/plugins#add-with-a-link) for the local folder option.

## Use the screen

Tap a medicine for its details. A small tile shows the lines that fit. The detail screen gives access to the rest, with **Next** and **Previous** when needed.

- **Record** shows the child, medicine, amount and any recent-dose or limit warning before confirmation. The four-hour indicator mirrors the Lovelace card. The integration may combine entries recorded within two minutes.
- **48h log** or the progress bar opens the newest entries first. **Remove** asks for confirmation and submits the original time and amount of the selected entry.
- **Reset** clears only the selected child's last 24 hours for the selected medicine. Older entries may still appear in the 48-hour log.
- **Back** cancels a confirmation, leaves the log or closes the details. If an update times out, check the record in Home Assistant before retrying.

The screen uses the integration's rolling totals and warnings. A consultation warning blocks edits. An unavailable or mismatched sensor cannot receive an action. Changes are reflected after Home Assistant updates the sensor.

## Tile options

| Group | Controls |
| --- | --- |
| Child and title | Clear the title to hide it. Toggle name, age, weight, date of birth and weight update date separately. |
| Medicines | Show or hide paracetamol and ibuprofen. Choose a separate record size for each medicine. |
| Information | Toggle medicine name, dose size, dose count with maximum, amount with maximum, bar, percentage, last dose time, elapsed time and rule note. |
| Controls | Toggle Record, Reset, history and removal. Hiding history also hides removal. |

**Auto (Lovelace card)** follows the card's age-based record presets. It can differ from **Home Assistant sensor amount**, which uses `recommended_dose_mg`. The manual choices match the card's liquid and tablet presets. For example, the card's 120 mg/5 ml option records 120 mg. It does not ask for a volume. A custom medicine uses its sensor amount. Display preferences never suppress consultation warnings or the identity and amount on a confirmation.

## How the two rows stay in sync

The lookup script matches the other medicine by child ID and medicine within the Child Medication Dosage integration. Renamed sensors work. An unavailable, missing or ambiguous match leaves that row disabled. The screen checks the match again when opening its details. Automatic pairing refreshes the second row every minute while visible and after changes made on the screen.

For live updates from both sensors, choose the other medicine's sensor under **Second sensor override**. This also works with custom medicines. Both rows then use Tessera's subscriptions and the lookup script is used only to load the second log. You can display both rows without installing the script by setting this override. If you only want one medicine, turn off the other switch.

The primary sensor supplies up to 11 exact log timestamps. The script returns up to 24 for the other medicine, subject to Tessera's message size. Check Home Assistant for additional entries if the screen indicates a partial log.

### Optional history template

Tessera maps nested log entries only for the primary sensor. As an alternative to the script, set **Second sensor override** to a flat history sensor made with the [included template blueprint](home-assistant/dose_history.yaml).

To use the blueprint, copy it to `config/blueprints/template/hjennerway/dose_history.yaml`. Follow Home Assistant's [template blueprint instructions](https://www.home-assistant.io/integrations/template/#using-blueprints) with your own source entity, name and unique ID.

```yaml
template:
  - use_blueprint:
      path: hjennerway/dose_history.yaml
      input:
        source: sensor.example_ibuprofen_24h
    name: Example ibuprofen history
    unique_id: example_ibuprofen_history
```

Choose the resulting history sensor in Tessera. It mirrors the source without creating a second medicine in the Lovelace card.

## Verification

The Python suite uses Tessera's own folder validator and message encoder. Set `TESSERA_ROOT` to a checkout of [Tessera Screen Manager](https://github.com/MaxGramser/homeassistant_espscreen), install the app's Python test dependencies and Jinja2, then run `python -m unittest discover -s tests -v`.

Set `DOSE_FIXTURE=.check/message.json` with an existing `.check` directory to generate a synthetic paired tile for [the desktop interaction tests](tests/host.cpp). These link the plugin against Tessera's plugin API headers, ArduinoJson 7 and LVGL 9.5 with a simulated ESPHome component and service transport. They never call a real Home Assistant server.
