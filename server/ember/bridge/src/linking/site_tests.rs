use std::sync::Arc;

use ember_protocol::moderation::Kind;

use super::Site;
use crate::{
    Keys,
    ctx::Ctx,
    fixtures::{NOW, OLD_DISCORD, case, link, player, with_db},
    moderation::{open, standing},
    testing::{TempDir, loopback_config},
};

/// Another Discord account from 2016.
const OTHER_DISCORD: &str = "175928847299117064";

/// A case that holds an Ember ID only through its Discord account stays on
/// the Ember ID when it connects another account, and when it disconnects
/// the account. Connecting puts every case in force on the Ember ID itself,
/// so the hold is set up by moving the account over without that.
#[tokio::test]
async fn a_case_held_through_the_old_discord_account_stays_on_the_ember_id() {
    with_db(|tx| {
        let dir = TempDir::new("ember-site-cases");
        let ctx = Ctx {
            config: Arc::new(loopback_config(&dir, "http://127.0.0.1:1")),
            keys: Arc::new(Keys::generate()),
            now: NOW,
        };
        for ember_id in ["first", "second", "third"] {
            player(tx, ember_id, None);
        }
        link(tx, "first", OLD_DISCORD);
        let ban = open(tx, &case(Kind::Ban, "first", None), "moderator1", NOW)?;
        tx.execute("UPDATE discord_accounts SET ember_id = 'second'", [])?;
        let barred =
            |ember_id| standing(tx, ember_id, NOW).map(|held| held.barred.map(|case| case.case));
        assert_eq!(barred("second")?, Some(ban));

        Site::Discord.connect(tx, &ctx, "second", OTHER_DISCORD, "player2", None)?;
        assert_eq!(barred("second")?, Some(ban));

        // The released account still holds the case, and passes it on.
        link(tx, "third", OLD_DISCORD);
        assert_eq!(barred("third")?, Some(ban));
        Site::Discord.disconnect(tx, &ctx, "third")?;
        assert_eq!(barred("third")?, Some(ban));
        Ok(())
    })
    .await;
}
