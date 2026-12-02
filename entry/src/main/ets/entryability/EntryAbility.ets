import { AbilityConstant, ConfigurationConstant, UIAbility, Want } from '@kit.AbilityKit';
import { hilog } from '@kit.PerformanceAnalysisKit';
import { window } from '@kit.ArkUI';
import { BusinessError } from '@kit.BasicServicesKit';

const DOMAIN = 0x0000;

export default class EntryAbility extends UIAbility {
  onCreate(want: Want, launchParam: AbilityConstant.LaunchParam): void {
    hilog.info(DOMAIN, 'Aquarium', '%{public}s', 'Ability onCreate');
  }

  onDestroy(): void {
    hilog.info(DOMAIN, 'Aquarium', '%{public}s', 'Ability onDestroy');
  }

  onWindowStageCreate(windowStage: window.WindowStage): void {
    hilog.info(DOMAIN, 'Aquarium', '%{public}s', 'Ability onWindowStageCreate');

    windowStage.loadContent('pages/Index', (err) => {
      if (err.code) {
        hilog.error(DOMAIN, 'Aquarium', 'Failed to load the content. Cause: %{public}s', JSON.stringify(err));
        return;
      }
      hilog.info(DOMAIN, 'Aquarium', 'Succeeded in loading the content.');
    });

    try {
      const mainWindow: window.Window = windowStage.getMainWindowSync();
      // Immersive: draw the aquarium underneath the status bar and navigation bar.
      mainWindow.setWindowLayoutFullScreen(true).catch((error: BusinessError) => {
        hilog.warn(DOMAIN, 'Aquarium', 'setWindowLayoutFullScreen failed: %{public}s', JSON.stringify(error));
      });
      mainWindow.setWindowSystemBarEnable([]).catch((error: BusinessError) => {
        hilog.warn(DOMAIN, 'Aquarium', 'setWindowSystemBarEnable failed: %{public}s', JSON.stringify(error));
      });
      // Keep the tank alive while the user watches the fish.
      mainWindow.setWindowKeepScreenOn(true).catch((error: BusinessError) => {
        hilog.warn(DOMAIN, 'Aquarium', 'setWindowKeepScreenOn failed: %{public}s', JSON.stringify(error));
      });

      mainWindow.setWindowSystemBarProperties({
        statusBarContentColor: '#E8FBFF',
        navigationBarContentColor: '#E8FBFF'
      }).catch((error: BusinessError) => {
        hilog.warn(DOMAIN, 'Aquarium', 'setWindowSystemBarProperties failed: %{public}s', JSON.stringify(error));
      });
    } catch (err) {
      hilog.error(DOMAIN, 'Aquarium', 'Failed to configure the window. Cause: %{public}s', JSON.stringify(err));
    }

    try {
      this.context.getApplicationContext().setColorMode(ConfigurationConstant.ColorMode.COLOR_MODE_DARK);
    } catch (err) {
      hilog.error(DOMAIN, 'Aquarium', 'Failed to set colorMode. Cause: %{public}s', JSON.stringify(err));
    }
  }

  onWindowStageDestroy(): void {
    hilog.info(DOMAIN, 'Aquarium', '%{public}s', 'Ability onWindowStageDestroy');
  }

  onForeground(): void {
    hilog.info(DOMAIN, 'Aquarium', '%{public}s', 'Ability onForeground');
  }

  onBackground(): void {
    hilog.info(DOMAIN, 'Aquarium', '%{public}s', 'Ability onBackground');
  }
}
