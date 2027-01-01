# Google OAuth setup

No shared Google credentials ship with Boltmail. You connect using a Desktop OAuth client from a Google Cloud project you control.

## Use your own Google client

Choose **Google** on the welcome screen to open the four-step in-app guide.

- **Import JSON or enter manually:** Google creates a JSON file for your **Desktop app** in step 4 containing the client ID and secret. Click **Choose JSON file**, drop the file onto the guide, or paste its contents. Review the details before saving, or choose **Enter manually**. Boltmail accepts Google's `installed` JSON format and uses its own Google endpoints, local callback, and PKCE. Keep the downloaded file private.
- **Credential storage:** **Save client** returns you to the welcome screen without starting sign-in. Boltmail stores the client ID, optional secret, and Contacts choice in macOS Keychain, Windows Credential Manager, or Linux Secret Service (separate from your Google account login). If saving fails, unlock the credential store and retry, or choose **For this session** to keep the client in memory until you quit.
- **Managing or forgetting a client:** **Google** uses the saved client after a restart or sign-out. Choose **Manage Google client** on the welcome screen to edit the setup (save edits before signing in again), or **Forget client** before making edits to remove the device setup while leaving any saved mail index intact.
- **Changing a connected account's client:** Choose **Settings → Privacy → Google sign-in → Manage** and authorize the same Google account. Cancelling leaves the current account connected.

<details>
  <summary>See the four-step Google setup guide</summary>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="boltmail-google-client.png">
    <img src="boltmail-google-client-light.png" alt="Four steps in Google Cloud, with a choice between Google’s JSON file and manual entry">
  </picture>
</details>

## Create a Google client

The in-app guide links directly to these four steps. Boltmail automatically requests [the required scopes](#google-oauth-scopes), adjusted for Contacts and optional [Pub/Sub](live-mail.md). Each OAuth project has its own enabled APIs, audience, and consent settings.

1. **Enable APIs:** [Enable Gmail, Calendar, and People together](https://console.cloud.google.com/flows/enableapi?apiid=gmail.googleapis.com,calendar-json.googleapis.com,people.googleapis.com) in one Google Cloud project. If you turn off Google Contacts, the guide omits People.
2. **Configure Auth Platform:** Open [Google Auth Platform](https://console.cloud.google.com/auth/overview) in that project. Choose **Get started** if prompted and enter the app name and contact details. If your audience is **External** and the app is in **Testing**, add your own addresses under [Audience → Test users](https://console.cloud.google.com/auth/audience). Google [expires test authorizations after seven days](https://support.google.com/cloud/answer/15549945); you can re-authorize with your saved client.
3. **Add scopes:** Choose **Copy scopes and open Data Access** in the guide. In [Data Access](https://console.cloud.google.com/auth/scopes), use **Add or remove scopes → Manually add scopes** to paste the list when needed, then save.
4. **Create a Desktop client:** In [Clients](https://console.cloud.google.com/auth/clients), create a [Desktop app](https://developers.google.com/identity/protocols/oauth2/native-app), download its JSON, and import it in Boltmail. Web clients, API keys, and service accounts cannot be used for desktop sign-in.

## Upgrading from a shared client

Mailboxes previously connected through a client bundled in an older build pause sync until you supply your own client. Choose the original Google account when reconnecting—Boltmail preserves your local mail index, account settings, and drafts. Accounts already using a personal client keep their existing sign-in.

## Google OAuth scopes

In [Data Access](https://console.cloud.google.com/auth/scopes) → **Add or remove scopes**, paste these eight entries into [Manually add scopes](https://support.google.com/cloud/answer/15549135?hl=en) for the default setup with Google Contacts, then choose **Add to table**, **Update**, and **Save** (Google may have pre-selected the first three):

```text
openid
https://www.googleapis.com/auth/userinfo.email
https://www.googleapis.com/auth/userinfo.profile
https://mail.google.com/
https://www.googleapis.com/auth/calendar.calendarlist.readonly
https://www.googleapis.com/auth/calendar.events
https://www.googleapis.com/auth/contacts.readonly
https://www.googleapis.com/auth/contacts.other.readonly
```

### What each scope is used for

- **Sign-in and profile photo:** `openid`, `email`, and `profile` (full `userinfo` URLs in the console).
- **[Gmail](https://developers.google.com/workspace/gmail/imap/xoauth2-protocol):** `https://mail.google.com/` covers both the Gmail API and IMAP. This restricted permission includes permanent deletion; Boltmail's IMAP reader only lists folders and reads message IDs, headers, and flags. Include the full scope and demonstrate the IMAP workflow if submitting for Google verification.
- **[Calendar](https://developers.google.com/workspace/calendar/api/auth):** `calendar.calendarlist.readonly` and `calendar.events` list your calendars and let you view and edit events.
- **Google Contacts:** `contacts.readonly` and `contacts.other.readonly` cover saved contacts and [Other contacts](https://developers.google.com/people/api/rest/v1/otherContacts/list). If either is missing, enable the [People API](https://console.cloud.google.com/apis/library/people.googleapis.com) in your OAuth project. Boltmail requests only names, email addresses, and photos to match senders and find recipients locally. To omit both, turn off **Privacy & permissions → Google Contacts** before sign-in (your own profile photo still works). **Indexing contacts** runs alongside mail; with offline caching enabled, the composer uses saved contacts on restart while resuming incomplete pages.
- **Optional push updates:** Add `https://www.googleapis.com/auth/pubsub` only if you configure a [Pub/Sub topic and pull subscription](live-mail.md#optional-google-cloud-setup). Standard sync works without it.

## Boltmail's Google Auth Platform branding

| Field | Public address |
| --- | --- |
| Application home page | Your own site (not published yet) |
| Application privacy policy link | Your own site (not published yet) |
| Application terms of service link | Your own site (not published yet) |

Publish these pages before asking Google to verify the app. In [Branding](https://console.cloud.google.com/auth/branding), add your domain to **Authorized domains** and confirm the project owner or editor has [verified ownership](https://support.google.com/cloud/answer/13807376?hl=en) in Search Console. Review Google's [privacy requirements](https://support.google.com/cloud/answer/13806988?hl=en) when app features or data handling change. These public links are separate from the desktop sign-in callback.

---

**Next:** [Manage multiple accounts and local storage →](accounts.md)
